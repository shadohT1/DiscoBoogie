#define NOMINMAX
#include "hud_internal.hpp"
#include <Windows.h>
#include <cmath>
#include <cstdio>

// Connects match::Tracker to the game, to the panels and to the editor's
// preview. A preview fills its own tracker and never touches the live one.
namespace hud
{
    using namespace match;
    static Tracker live_;
    static bool scripted = false;
    static int self = 0;

    static double Now() { return GetTickCount64()*.001; }

    // Client side of the retail 1.40 PlayerManager. The constructor publishes
    // both pointers and the destructor clears them.
    namespace engine
    {
        template<class T> T& At(char* p, size_t offset) { return *reinterpret_cast<T*>(p+offset); }
        constexpr unsigned mask = 0xdeadbeef;
        constexpr size_t rep = 0x419c, firstTeam = 0x41fc, line = 0x204;

        static char* Manager()
        {
            auto pm = *reinterpret_cast<char**>(0x006d4fdc);
            if (!pm || At<unsigned>(pm,0) != 0x0065d3fc || At<char>(pm,0x54) || !At<char*>(pm,0x4c)) return nullptr;
            return pm;
        }

        template<class F> void Clients(char* pm, F&& each)
        {
            auto p = At<char*>(pm,0x344f4);
            for (int i = 0; p && i < 128; ++i)
            {
                const auto name = reinterpret_cast<const char*>(At<unsigned>(p,0x10)^mask);
                if (name) each(At<int>(p,0xc),std::string_view(name,strnlen(name,64)),At<int>(p,0x18),
                    std::string_view(p+0xb4,strnlen(p+0xb4,256)));
                p = reinterpret_cast<char*>(At<unsigned>(p,0x1c4)^mask);
            }
        }

        static int TeamOf(std::string_view who)
        {
            int found = Unseen;
            if (auto pm = Manager())
                Clients(pm,[&](int, std::string_view name, int team, std::string_view) { if (name == who) found = team; });
            return found;
        }

        static void Read(Tracker& t, double now)
        {
            auto pm = Manager();
            if (!pm) return;
            const int id = At<int>(At<char*>(pm,0x4c),0x44);
            self = id;
            int team = Nobody;
            const bool duel = t.kind.goal == Deathmatch || t.kind.goal == TeamDeathmatch;
            Clients(pm,[&](int client, std::string_view name, int side, std::string_view score) {
                if (client == id) team = side;
                if (duel) t.Client(client,name,score,now);
            });
            if (duel) t.Depart(now);
            const int count = std::clamp(At<int>(pm,0x24ee4),0,maxTeams);
            std::array<std::string_view,maxTeams> names{};
            std::array<int,maxTeams> scores{};
            std::array<bool,maxTeams> sent{};
            for (int i = 0; i < count; ++i)
            {
                auto r = pm+firstTeam+i*rep;
                if (auto name = At<const char*>(r,8)) names[i] = {name,strnlen(name,64)};
                scores[i] = At<int>(r,0x110);
                sent[i] = At<char>(r,0x10) != 0;
            }
            t.Teams(count,names,team);
            // The server streams scores to the victory screen and the score
            // menu, and objective lines to the objectives screen.
            auto view = *reinterpret_cast<char**>(0x006d4fc4);
            const int screen = view ? At<int>(view,1000) : 1;
            t.Scores(scores,sent,screen == 3 || (t.menu && now-t.menu < .3),now);
            if (team < -1 || team >= count) return;
            std::array<std::string_view,lines> block;
            for (int i = 0; i < lines; ++i)
            {
                auto s = pm+firstTeam+team*ptrdiff_t(rep)+0x120+i*line;
                block[i] = {s,strnlen(s,line-4)};
            }
            t.Lines(block,now);
        }
    }

    static std::string Shown(std::string_view name)
    {
        Strip(name,"the ");
        std::string s(name);
        if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
        return s;
    }

    static std::string Minutes(double seconds)
    {
        char text[24];
        const int s = int(std::clamp(seconds,0.,5999.));
        std::snprintf(text,sizeof(text),"%d:%02d",s/60,s%60);
        return text;
    }

    static std::string FlagStatus(const Tracker& t, int team, double now)
    {
        const auto& f = t.teams[team];
        if (f.flag == Team::Carried) return "P"+f.carrier.substr(0,8);
        if (f.flag == Team::Field)
        {
            // Rabbit servers use their own time, which no message tells.
            const double left = t.kind.mode == TeamRabbit ? 0 : returnTime-(now-f.dropped);
            char text[24];
            std::snprintf(text,sizeof(text),"DDROP %.1f",left);
            return f.dropped > 0 && left > 0 ? text : "DDROPPED";
        }
        return f.flag == Team::Home || t.fresh ? "H" : "PUNKNOWN";
    }

    // Own team first, then the others in a fixed order, so a color never
    // changes sides when a score does.
    static int Tone(const Tracker& t, int team)
    {
        if (team < 0) return team == Nobody ? Cell::Open : Cell::Unsure;
        if (team == t.Ours()) return 0;
        return team < t.Ours() ? team+1 : team;
    }

    static void Objectives(Board& b, const Tracker& t, double now)
    {
        for (const auto& o : t.objectives)
        {
            Cell c{Shown(o.name),{},Tone(t,o.team)};
            c.column = t.kind.goal == DefendDestroy && o.type == Objective::Target ? o.team != t.Ours() : -1;
            switch (o.state)
            {
            case Objective::Home: c.value = o.type == Objective::Flag ? "Not found" : "Open"; break;
            case Objective::Destroyed: c.out = true; break;
            case Objective::Carried: c.value = o.carrier; c.moving = true; break;
            case Objective::Field:
                c.tone = Cell::Loose;
                c.value = o.since > 0 && now-o.since < returnTime && t.kind.mode != Training ?
                    "Drop "+Minutes(std::ceil(returnTime-(now-o.since))) : "Dropped";
                break;
            default: break;
            }
            b.cells.push_back(std::move(c));
        }
    }

    void Compose(Frame& f, const Tracker& t, int me, double now)
    {
        f.mode = t.kind.mode;
        f.board = {};
        auto& b = f.board;
        b.title = titles[f.mode];
        if (t.limit > 0) b.note = "First to "+std::to_string(t.limit);
        const int sides[] = {t.Ours(),t.Theirs()};

        if (match::Flags(f.mode))
        {
            // Core/Team.cs owns the status as soon as its server sends flag
            // events. "U" means it has seen none for this flag yet.
            for (int i : {0,1})
                if (f.status[i].starts_with('U')) f.status[i] = FlagStatus(t,sides[i],now);
            return;
        }

        f.dim[0] = f.dim[1] = false;
        for (int i : {0,1})
        {
            const auto& team = t.teams[sides[i]];
            f.scores[i] = team.scored ? team.score : -1;
            f.dim[i] = !t.Current(sides[i],now);
        }
        const bool sync = f.scores[0] < 0 || f.scores[1] < 0;
        const double age = now-std::min(t.teams[sides[0]].at,t.teams[sides[1]].at);
        auto hint = [&]() {
            if (!t.listed) b.hint = "Open Objectives to list them all";
            else if (t.teams[sides[0]].stale) b.hint = "Open the score menu for the new score";
            else if (sync) b.hint = "Open the score menu for scores";
            else if (f.dim[0] || f.dim[1]) b.hint = "Scores are "+Minutes(age)+" old";
        };

        switch (f.mode)
        {
        case CaptureHold:
        case FindRetrieve:
            for (int i : {0,1}) f.status[i] = "P"+(t.listed || !t.objectives.empty() || t.fresh ?
                std::to_string(t.Held(sides[i]))+" HELD" : std::string("NO DATA"));
            Objectives(b,t,now);
            hint();
            break;
        case DefendDestroy:
            for (int i : {0,1})
            {
                const auto [alive,all] = t.Standing(sides[i]);
                // Messages only name what was destroyed. The total comes from the list.
                f.status[i] = "P"+(t.listed ? std::to_string(alive)+" OF "+std::to_string(all)+" UP" :
                    all ? std::to_string(all)+" LOST" : std::string(t.fresh ? "NONE LOST" : "NO DATA"));
            }
            Objectives(b,t,now);
            hint();
            break;
        case Deathmatch:
        {
            const auto rank = t.Rank(me);
            const auto mine = t.players.find(me);
            const bool counted = t.Counted(me);
            // Without kill events the list is only as good as its last update.
            f.dim[0] = f.dim[1] = counted && !t.kills && now-std::max(t.menu,mine->second.at) > 10;
            if (t.own < 0)
            {
                f.scores[0] = -1;
                f.status[0] = "PWATCHING";
            }
            else
            {
                f.scores[0] = counted ? mine->second.kills : -1;
                f.status[0] = rank.known && counted ? "P#"+std::to_string(rank.rank)+" OF "+std::to_string(rank.count) : "PNO DATA";
            }
            f.scores[1] = rank.known && rank.leader ? rank.leader->kills : -1;
            f.status[1] = !rank.known || !rank.leader ? "POPEN SCORES" :
                t.own >= 0 && mine != t.players.end() && rank.leader == &mine->second ? "DYOU LEAD" :
                "P"+rank.leader->name.substr(0,12);
            break;
        }
        case TeamDeathmatch:
        {
            const auto mine = t.players.find(me);
            f.status[0] = t.own < 0 ? "PWATCHING" :
                "PYOU "+(t.Counted(me) ? std::to_string(mine->second.kills) : std::string("--"));
            f.status[1] = "P"+t.teams[sides[1]].name.substr(0,14);
            break;
        }
        case MultipleTeam:
            if (t.teamCount && t.kind.goal != Unknown)
                b.title = std::to_string(t.teamCount)+" Teams: "+titles[t.kind.goal];
            for (int i = 0; i < t.teamCount; ++i)
            {
                const auto& team = t.teams[i];
                Cell c{team.name,team.scored ? std::to_string(team.score) : "--",Tone(t,i)};
                c.own = t.own == i;
                c.dim = !t.Current(i,now);
                if (t.kind.goal == CTF || t.kind.goal == LT)
                {
                    const auto s = FlagStatus(t,i,now);
                    c.note = s[0] == 'H' ? "Home" : s == "PUNKNOWN" ? "--" : s.substr(1);
                    if (s[0] == 'D') c.note[0] = 'D', c.loose = true;
                }
                else if (t.kind.goal == DefendDestroy)
                    c.note = t.listed ? std::to_string(t.Standing(i).first)+" up" : "--";
                else if (t.kind.goal == CaptureHold || t.kind.goal == FindRetrieve)
                    c.note = t.listed || t.fresh || !t.objectives.empty() ? std::to_string(t.Held(i))+" held" : "--";
                b.cells.push_back(std::move(c));
            }
            b.table = true;
            {
                double oldest = 1e18;
                bool old = false, none = false;
                for (int i = 0; i < t.teamCount; ++i)
                {
                    oldest = std::min(oldest,t.teams[i].at);
                    old |= !t.Current(i,now);
                    none |= !t.teams[i].scored;
                }
                if (none) b.hint = "Open the score menu for scores";
                else if (old) b.hint = "Scores are "+Minutes(now-oldest)+" old";
            }
            break;
        case Rabbit:
        {
            Cell c{"Waiting for flag news",{},Cell::Unsure};
            for (const auto& team : t.teams)
                if (team.flag == Team::Carried) c = {team.carrier,"Has the flag",0};
                else if (team.flag == Team::Field) c = {"Flag dropped",{},Cell::Loose};
                else if (team.flag == Team::Home) c = {"Flag at its stand",{},Cell::Open};
                else continue;
            b.cells.push_back(std::move(c));
            break;
        }
        case Training:
            b.note = t.mission;
            // 5_CTF and similar names sort the stock training menu.
            if (const auto at = b.note.find_first_not_of("0123456789_ "); at != std::string::npos) b.note.erase(0,at);
            for (auto& c : b.note) if (c == '_') c = ' ';
            Objectives(b,t,now);
            break;
        default: break;
        }
    }

    // FieldHUD.acs.cs reports what the script API already knows. The name of
    // the resulting mode goes back, so both sides use the same detection.
    const char* __cdecl MatchCommand(void*, int, int argc, const char** args)
    {
        auto arg = [&](int i) { return std::string_view(i < argc ? args[i] : ""); };
        const auto what = arg(1);
        const double now = Now();
        live_.teamOf = engine::TeamOf;
        scripted = true;
        if (what == "message") live_.Message(arg(2),now);
        else if (what == "menu") live_.menu = now;
        else if (what == "mission") live_.Mission(arg(2),arg(3),arg(4));
        else if (what == "change") live_.Forget(true,now);
        else if (what == "join") live_.Forget(false,now);
        else if (what == "start") live_.Start(now);
        else if (what == "kill" && argc > 3) live_.Kill(std::atoi(args[2]),std::atoi(args[3]),now);
        else if (what == "flag" && argc > 3)
            live_.Flag(std::atoi(args[3]),arg(2) == "taken" ? Team::Carried : arg(2) == "dropped" ? Team::Field : Team::Home,arg(4),now);
        return titles[live_.kind.mode];
    }

    // Core/Team.cs counts captures from the moment this player joined. Add
    // them to the last score the server sent, if it has sent one.
    static void Captures(Frame& f, const Tracker& t, double now)
    {
        static struct { int base = 0, counted = 0, team = -1; double at = -1, seen = 0; } sides[2];
        const int teams[] = {t.Ours(),t.Theirs()};
        for (int i : {0,1})
        {
            auto& s = sides[i];
            const auto& team = t.teams[teams[i]];
            if (!team.scored)
            {
                f.scores[i] = -1;
                continue;
            }
            if (s.at != team.at || s.team != teams[i]) s = {team.score,f.scores[i],teams[i],team.at,now};
            // The same capture can reach the script a moment after the score.
            else if ((s.base && now-s.seen < .5) || f.scores[i] < s.counted) s.counted = f.scores[i];
            f.scores[i] = s.base+f.scores[i]-s.counted;
            f.dim[i] = team.stale && f.status[0].starts_with('U') && f.status[1].starts_with('U');
        }
    }

    void Follow(Frame& f, bool retail)
    {
        // An older script sends no match events. Keep its two-score rule.
        if (!scripted) return;
        const double now = Now();
        if (retail) engine::Read(live_,now);
        if (f.mode == match::Unknown)
        {
            // The script hasn't followed this mode yet. Don't show what it
            // last sent for another one.
            const int sides[] = {live_.Ours(),live_.Theirs()};
            for (int i : {0,1})
            {
                f.scores[i] = live_.teams[sides[i]].scored ? live_.teams[sides[i]].score : -1;
                f.status[i] = "U";
            }
        }
        else if (match::Flags(live_.kind.mode)) Captures(f,live_,now);
        Compose(f,live_,self,now);
    }

    // Real server messages and objective lines, so a preview goes through the
    // same parser and layout code as a match.
    void Sample(Frame& f, Mode mode, bool busy, bool waiting, double time)
    {
        Tracker t;
        constexpr double now = 1000;
        t.teamOf = [](std::string_view who) { return who == "Vesper" ? 0 : who == "Kestrel" ? 1 : who == "Ion" ? 2 : 3; };
        t.Forget(!waiting,now-300);
        const int count = mode == MultipleTeam ? 4 : mode == Deathmatch || mode == Rabbit || mode == Training ? 1 : 2;
        static const char* const types[] = { "","Capture the Flag","LT Maps","Capture and Hold","Defend and Destroy",
            "Find and Retrieve","Deathmatch","Deathmatch","Multiple Team","Rabbit","Trabbit","Training" };
        static_assert(std::size(types) == ModeCount);
        t.Mission(types[mode],mode == MultipleTeam ? "Mission Type: <f0> Capture and Hold\n" : "",mode == Training ? "3_Towers" : "");
        t.Teams(count,{"Blood Eagle","Diamond Sword","Phoenix","Star Wolf"},0);
        std::array<std::string_view,lines> block{};
        const double tick = std::fmod(time,40.);
        switch (waiting ? Unknown : mode)
        {
        case CaptureHold:
            block = {"<f1>   - 200 points needed to win the mission.",
                "<f1>   - Team Blood Eagle score = 84","<f1>   - Team Diamond Sword score = 61",
                "<Btower_teamcontrol.png>\nDefend the North Tower to retain 5 points per minute.",
                "<Btower_enemycontrol.png>\nCapture the South Tower from the Diamond Sword team to gain 5 points per minute.",
                "<Btower_teamcontrol.png>\nDefend the Bridge to retain 5 points per minute.",
                "<Btowers_neutral.png>\nClaim the Control Room to gain 5 points per minute."};
            break;
        case DefendDestroy:
            block = {"<f1>   - 60 points needed to win the mission.",
                "<f1>   - Team Blood Eagle score = 20","<f1>   - Team Diamond Sword score = 10",
                "<Bitem_ok.png>\nDefend Main Generator.","<Bitem_ok.png>\nDefend Solar Panel.",
                "<Bitem_damaged.png>\nYour team failed to defend Radar",
                "<Bitem_damaged.png>\nDestroy Diamond Sword objective, Main Generator(10 points).",
                "<Bitem_ok.png>\nYour team successfully destroyed the Diamond Sword Solar Panel objective.",
                "<Bitem_ok.png>\nYour team successfully destroyed the Diamond Sword Radar objective."};
            break;
        case FindRetrieve:
            block = {"<f1>   - 100 points needed to win the mission.",
                "<f1>   - Team Blood Eagle score = 32","<f1>   - Team Diamond Sword score = 27",
                "<Bflag_atbase.png>\nDefend Ruby Flag.","<Bflag_atbase.png>\nDefend Jade Flag.",
                "<Bflag_enemycaptured.png>\nGrab Onyx Flag from the Diamond Sword team.",
                "<Bflag_neutral.png>\nGrab Opal Flag and convey it to an empty flag stand.",
                "<Bflag_atbase.png>\nConvey Topaz Flag to an empty flag stand. (carried by Vesper)"};
            break;
        case MultipleTeam:
            block = {"<f1>   - 200 points needed to win the mission.",
                "<f1>   - Team Blood Eagle score = 48","<f1>   - Team Diamond Sword score = 71",
                "<f1>   - Team Phoenix score = 35","<f1>   - Team Star Wolf score = 12",
                "<Btower_teamcontrol.png>\nDefend the Hill to retain 5 points per minute.",
                "<Btower_enemycontrol.png>\nCapture the Ridge from the Diamond Sword team to gain 5 points per minute.",
                "<Btower_enemycontrol.png>\nCapture the Gate from the Diamond Sword team to gain 5 points per minute.",
                "<Btower_enemycontrol.png>\nCapture the Well from the Phoenix team to gain 5 points per minute."};
            break;
        case Training:
            block = {"<f1><Btower_teamcontrol.png>\nDefend Tower 1 to retain 5 points.",
                "<f1><Btowers_neutral.png>\nClaim Tower 2 to gain 5 points.","<f1><Btowers_neutral.png>\nClaim Tower 3 to gain 5 points."};
            break;
        default: break;
        }
        t.Lines(block,now-2);
        if (mode == Deathmatch || mode == TeamDeathmatch)
        {
            const char* names[] = {"Vesper","Kestrel","Ion","Sable","Orrin","Lumen"};
            for (int i = 0; i < 6; ++i)
            {
                char score[64];
                const int kills[] = {14,19,11,8,8,3}, deaths[] = {7,8,9,9,12,10};
                std::snprintf(score,sizeof(score),"%%n\t %d\t  %d\t  0.0%%\t%%p\t %%l",kills[i],deaths[i]);
                t.Client(i+1,names[i],waiting ? "" : score,now-2);
            }
            if (mode == TeamDeathmatch && !waiting) t.Message("Blood Eagle: 41, Diamond Sword: 38",now-2);
        }
        if (mode == Rabbit && !waiting) t.Flag(0,Team::Carried,"Kestrel",now-20);
        if (busy)
            switch (mode)
            {
            case CaptureHold:
            case MultipleTeam:
                t.Message("Kestrel captured the "+std::string(mode == MultipleTeam ? "Hill" : "Bridge")+" from the Blood Eagle team!",now);
                for (auto& team : t.teams) team.at = now-75;
                break;
            case DefendDestroy: t.Message("Blood Eagle objective Solar Panel destroyed.",now); break;
            case FindRetrieve:
                t.Message("Kestrel took Jade Flag from the Blood Eagle team.",now-20);
                t.Message("Vesper dropped Topaz Flag!",now-tick);
                break;
            case Deathmatch: for (int i = 0; i < 9; ++i) t.Kill(1,2,now); break;
            case TeamDeathmatch: t.teams[0].at = t.teams[1].at = now-60; break;
            case Rabbit: t.Flag(0,Team::Field,{},now); break;
            case Training: t.Message("You claimed Tower 2 for the Blood Eagle team!",now); break;
            default: break;
            }
        for (int i : {0,1}) f.dim[i] = false;
        if (match::Flags(mode))
        {
            const Frame normal;
            for (int i : {0,1})
            {
                f.scores[i] = waiting ? -1 : normal.scores[i];
                f.status[i] = waiting ? "U" : "H";
            }
            if (busy)
            {
                char timer[24];
                std::snprintf(timer,sizeof(timer),"DDROP %.1f",20-std::fmod(time,20.));
                f.status[0] = timer;
                f.status[1] = "PFlag carrier";
            }
        }
        Compose(f,t,1,now);
    }
}
