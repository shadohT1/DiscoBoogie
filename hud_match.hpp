#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// What the client knows about the current match. No Windows, OpenGL or game
// access here, so tools/hud_match_test.cpp can run it against real missions.
//
// A server only sends objective lines while the objectives screen is open and
// scores while the score menu is open. Messages and events are the live
// source. Lines and scores correct them whenever the player opens a screen.
namespace hud::match
{
    enum Mode { Unknown, CTF, LT, CaptureHold, DefendDestroy, FindRetrieve, Deathmatch,
        TeamDeathmatch, MultipleTeam, Rabbit, TeamRabbit, Training, ModeCount };
    inline const char* const titles[] = { "Unknown", "Capture the Flag", "LT", "Capture and Hold",
        "Defend and Destroy", "Find and Retrieve", "Deathmatch", "Team Deathmatch", "Multiple Team",
        "Rabbit", "Team Rabbit", "Training" };
    static_assert(std::size(titles) == ModeCount);

    struct Kind { Mode mode = Unknown, goal = Unknown; bool operator==(const Kind&) const = default; };

    inline bool Flags(Mode m) { return m == CTF || m == LT || m == TeamRabbit; }

    // Mission descriptions vary in case, and write "&", "And" and "and".
    inline std::string Fold(std::string_view s)
    {
        std::string out;
        for (unsigned char c : s)
        {
            if (c == '&') out += "and";
            else if (std::isalnum(c)) out += char(std::tolower(c));
        }
        return out;
    }

    inline Mode Named(std::string_view text)
    {
        const auto s = Fold(text);
        auto has = [&](const char* part) { return s.find(part) != std::string::npos; };
        if (has("training")) return Training;
        if (has("multipleteam")) return MultipleTeam;
        if (has("trabbit") || has("teamrabbit")) return TeamRabbit;
        if (has("rabbit")) return Rabbit;
        if (s == "lt" || s == "ltmaps" || has("ltstyle")) return LT;
        if (has("capturetheflag") || has("ctf")) return CTF;
        if (has("captureandhold") || s == "candh") return CaptureHold;
        if (has("defendanddestroy") || s == "dandd") return DefendDestroy;
        if (has("findandretrieve") || s == "fandr") return FindRetrieve;
        if (has("teamdeathmatch") || s == "tdm") return TeamDeathmatch;
        if (has("deathmatch") || s == "dm") return Deathmatch;
        return Unknown;
    }

    // "Balanced", "Open Call" and "LT Maps" are menu folders. The description
    // names the rules, but its "# of Teams" line is often wrong, so the count
    // comes from the server's own team list instead.
    inline Kind Classify(std::string_view type, std::string_view text, int teams)
    {
        std::string low(text);
        for (auto& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        Mode goal = Unknown;
        if (auto at = low.find("mission type:"); at != std::string::npos)
        {
            at += 13;
            while (at < text.size() && (text[at] == ' ' || text[at] == '<'))
                at = text[at] == '<' ? std::min(text.find('>',at),text.size()-1)+1 : at+1;
            goal = Named(text.substr(at,text.find_first_of("<\n",at)-at));
        }
        const Mode folder = Named(type);
        if (folder == Training || goal == Training) return {Training,Unknown};
        if (goal == Unknown && folder != MultipleTeam) goal = folder;
        if (folder == LT && goal == CTF) goal = LT;
        if (goal == Deathmatch && teams > 1) goal = TeamDeathmatch;
        if (folder == MultipleTeam || (teams > 2 && goal != Unknown)) return {MultipleTeam,goal};
        return {goal,goal};
    }

    constexpr int Nobody = -1, Unseen = -2;
    constexpr int maxTeams = 8, lines = 32;
    // 45 seconds and a 2.5 second fade in every stock flag script. Core/Team.cs
    // uses the same figure for the normal CTF timer.
    constexpr double returnTime = 47.5;

    struct Objective
    {
        enum Type { Tower, Target, Flag } type = Tower;
        enum State { Home, Held, Carried, Field, Destroyed } state = Home;
        std::string name, carrier;
        int team = Unseen;
        double since = 0;
        bool operator==(const Objective&) const = default;
    };

    struct Team
    {
        std::string name;
        int score = 0;
        bool scored = false;  // a score has arrived
        bool stale = false;   // and something has changed it since
        double at = 0;
        enum State { None, Home, Carried, Field } flag = None;
        std::string carrier;
        double dropped = 0;
    };

    struct Player
    {
        std::string name;
        int kills = 0, deaths = 0;
        double at = -10, seen = -10;
        size_t text = 0;
        int Ratio() const { return kills+deaths > 4 ? kills*100/(kills+deaths) : 0; }
    };

    inline bool Strip(std::string_view& s, std::string_view prefix)
    {
        if (!s.starts_with(prefix)) return false;
        s.remove_prefix(prefix.size());
        return true;
    }

    // Split "A <word> B". The last match, as a player can use the word in a name.
    inline bool Split(std::string_view s, std::string_view word, std::string_view& a, std::string_view& b, bool last = false)
    {
        const auto at = last ? s.rfind(word) : s.find(word);
        if (at == s.npos) return false;
        a = s.substr(0,at);
        b = s.substr(at+word.size());
        return true;
    }

    inline std::string_view Trim(std::string_view s, std::string_view junk = " \r\n\t")
    {
        const auto a = s.find_first_not_of(junk);
        return a == s.npos ? std::string_view{} : s.substr(a,s.find_last_not_of(junk)-a+1);
    }

    class Tracker
    {
    public:
        Kind kind;
        std::string mission;
        std::vector<Objective> objectives;
        std::array<Team,maxTeams> teams;
        int teamCount = 0, own = Unseen, limit = 0;
        bool fresh = false;    // present since the mission or match began
        bool listed = false;   // the objective list has been received
        bool synced = false;   // a complete client score list has been received
        bool kills = false;    // this server sends kill events
        double menu = 0;       // last time the score menu was seen open
        std::map<int,Player> players;
        // Resolves a name from a message to its team, using the live client list.
        int (*teamOf)(std::string_view) = [](std::string_view) { return Unseen; };

        // A new mission or match. Team names arrive separately and are live.
        // Everyone starts on zero, but only a player who was here knows that.
        void Reset(bool present, double now = 0)
        {
            objectives.clear();
            players.clear();
            for (auto& t : teams)
            {
                t = {t.name};
                t.scored = present;
                t.at = now;
            }
            limit = 0;
            fresh = present;
            listed = synced = kills = false;
        }

        // The first start belongs to the mission that just loaded, so its
        // objective list still holds. A later one is a restart. Some configs
        // report each start more than once, from the message and the event.
        void Start(double now)
        {
            if (started && now-begun < 5) return;
            begun = now;
            auto keep = std::move(objectives);
            const int goal = limit;
            const bool complete = listed;
            Reset(true,now);
            if (!started)
            {
                objectives = std::move(keep);
                limit = goal;
                listed = complete;
            }
            started = true;
        }

        // "change" and "join": nothing is known until the next description.
        void Forget(bool present, double now = 0)
        {
            Reset(present,now);
            started = false;
            pending = true;
            folder.clear();
            briefing.clear();
            mission.clear();
            kind = {};
            guess = Unknown;
        }

        void Mission(std::string_view type, std::string_view text, std::string_view name)
        {
            folder = type;
            briefing = text;
            mission = name;
            guess = Unknown;
            Loaded();
            Update();
        }

        // Engine team list. Count is zero between missions.
        void Teams(int count, const std::array<std::string_view,maxTeams>& names, int myTeam)
        {
            count = std::clamp(count,0,maxTeams);
            for (int i = 0; i < count; ++i)
                if (teams[i].name != names[i]) teams[i].name = names[i];
            own = myTeam;
            if (!count) Loaded();
            if (count != teamCount)
            {
                teamCount = count;
                Update();
            }
        }

        int Ours() const { return own >= 0 && own < teamCount ? own : 0; }
        int Theirs() const { return Ours() ^ 1; }

        int Find(std::string_view name) const
        {
            for (int i = 0; i < teamCount; ++i)
                if (!teams[i].name.empty() && teams[i].name == name) return i;
            return Unseen;
        }

        int Held(int team) const
        {
            int n = 0;
            for (const auto& o : objectives)
                n += o.type != Objective::Target && o.state == Objective::Held && o.team == team;
            return n;
        }

        // Own targets still standing, out of the ones seen so far.
        std::pair<int,int> Standing(int team) const
        {
            int alive = 0, all = 0;
            for (const auto& o : objectives)
                if (o.type == Objective::Target && o.team == team)
                {
                    ++all;
                    alive += o.state != Objective::Destroyed;
                }
            return {alive,all};
        }

        void Score(int team, int value, double now)
        {
            if (team < 0 || team >= maxTeams) return;
            auto& t = teams[team];
            t.score = value;
            t.scored = true;
            t.stale = false;
            t.at = now;
        }

        // The engine keeps the last score it was sent. Repeat it only while a
        // screen that receives scores is open, and ignore the values of the
        // last mission until the next one has loaded.
        void Scores(const std::array<int,maxTeams>& values, const std::array<bool,maxTeams>& sent, bool open, double now)
        {
            for (int i = 0; i < teamCount; ++i)
            {
                if (!pending && sent[i] && (open || !had[i] || last[i] != values[i])) Score(i,values[i],now);
                had[i] = sent[i];
                last[i] = values[i];
            }
        }

        // Towers and held flags pay out every five seconds. A score is only
        // current while a screen that receives it is open.
        bool Current(int team, double now) const
        {
            const auto& t = teams[team];
            const double window = kind.goal == TeamDeathmatch ? 45 : Ticking() ? 10 : 1e9;
            return t.scored && !t.stale && now-t.at < window;
        }

        void Flag(int team, Team::State state, std::string_view carrier, double now)
        {
            if (team < 0 || team >= maxTeams) return;
            auto& t = teams[team];
            if (state == Team::Field && t.flag != Team::Field) t.dropped = now;
            t.flag = state;
            t.carrier = state == Team::Carried ? carrier : std::string_view{};
            Evidence(CTF);
        }

        // Called for a server message with the sound tag already removed.
        void Message(std::string_view s, double now)
        {
            s = Trim(s);
            std::string_view who, what, rest;
            const bool end = s.ends_with('!') || s.ends_with('.');
            const auto body = end ? s.substr(0,s.size()-1) : s;

            if ((kind.goal == Deathmatch || kind.goal == TeamDeathmatch) && Totals(s,now)) return;

            // Towers. N claimed X for the T team! / N captured X from the T team!
            if (body.ends_with(" team"))
            {
                const auto line = body.substr(0,body.size()-5);
                if (Split(line," claimed ",who,rest) && Split(rest," for the ",what,rest,true) && Find(rest) >= 0)
                    return Hold(Objective::Tower,what,Find(rest),now);
                if (Split(line," captured ",who,rest) && Split(rest," from the ",what,rest,true) && Find(rest) >= 0)
                    return Hold(Objective::Tower,what,Taker(who,Find(rest)),now);
            }
            // T objective X destroyed.
            if (body.ends_with(" destroyed"))
                for (int i = 0; i < teamCount; ++i)
                {
                    rest = body.substr(0,body.size()-10);
                    if (teams[i].name.empty() || !Strip(rest,teams[i].name) || !Strip(rest," objective ")) continue;
                    auto& o = At(Objective::Target,rest,i);
                    if (o.state != Objective::Destroyed) Stale();
                    o.state = Objective::Destroyed;
                    Evidence(DefendDestroy);
                    return;
                }
            // Team flags. The possessive forms are addressed to this team only.
            if (body.ends_with(" flag"))
            {
                const auto line = body.substr(0,body.size()-5);
                const struct { const char* verb; int action; } verbs[] = {
                    {" took the ",0},{" dropped the ",1},{" returned the ",2},{" captured the ",3},
                    {" left the mission area while carrying the ",2} };
                for (auto [verb,action] : verbs)
                {
                    if (!Split(line,verb,who,rest,true)) continue;
                    const int team = Find(rest);
                    if (team < 0) continue;
                    if (action == 3) Stale();
                    return Flag(team,action == 0 ? Team::Carried : action == 1 ? Team::Field : Team::Home,
                        who == "You" ? "You" : who,now);
                }
            }
            if (own >= 0 && body == "Your flag was returned to base") return Flag(own,Team::Home,{},now);
            if (Split(body," flag was returned to base",who,rest) && Strip(who,"The ") && Find(who) >= 0)
                return Flag(Find(who),Team::Home,{},now);

            // Objective flags carry their own names.
            if (Split(s,"!  It was returned to its initial position.",what,rest) ||
                Split(s," was returned to its initial position.",what,rest))
            {
                // X ... / N didn't put X in a flag stand in time / N left the mission area while carrying X
                for (auto intro : {" didn't put "," didn't get "," left the mission area while carrying "})
                    if (Split(what,intro,who,rest)) what = rest;
                for (auto tail : {" was not put in a flag stand in time"," in a flag stand in time"," to a flag stand in time"})
                    if (Split(what,tail,who,rest)) what = who;
                return Loose(what,Objective::Home,{},now);
            }
            if (Split(body," was returned to your base",what,rest) && own >= 0)
                return Hold(Objective::Flag,what,own,now);
            if (Split(body," was returned to the ",what,rest) && rest.ends_with(" base") &&
                Find(rest.substr(0,rest.size()-5)) >= 0)
                return Hold(Objective::Flag,what,Find(rest.substr(0,rest.size()-5)),now);
            if (Strip(what = body,"Your team holds ") && own >= 0)
                return Hold(Objective::Flag,what,own,now);
            if (Split(body," team holds ",who,what) && Strip(who,"The ") && Find(who) >= 0)
                return Hold(Objective::Flag,what,Find(who),now);
            if (Split(body," conveyed ",who,rest) && Split(rest," to base",what,rest,true))
                return Hold(Objective::Flag,what,Taker(who,Unseen),now);
            if (kind.goal == FindRetrieve || kind.mode == Training)
            {
                if (Split(body," dropped ",who,what)) return Loose(what,Objective::Field,{},now);
                if (Split(body," took ",who,what))
                {
                    if (body.ends_with(" team") && Split(what," from the ",rest,who,true))
                    {
                        const auto flag = rest;
                        Split(body," took ",who,what);
                        return Loose(flag,Objective::Carried,who,now);
                    }
                    return Loose(what,Objective::Carried,who,now);
                }
            }
        }

        // The 32 objective lines of this player's team, or of the observers.
        // Only changed lines are read, so an old one can't undo a later
        // message. Returning to a team finds its old lines unchanged.
        void Lines(const std::array<std::string_view,lines>& block, double now)
        {
            auto& seen = hashes[std::clamp(own,-1,maxTeams-1)+1];
            for (int i = 0; i < lines; ++i)
            {
                const auto h = block[i].empty() ? 0 : std::hash<std::string_view>{}(block[i]);
                if (h == seen[i]) continue;
                seen[i] = h;
                if (!pending) Line(block[i],now);
            }
        }

        void Kill(int killer, int victim, double now)
        {
            kills = true;
            // The score list may already include this kill if it is open.
            auto count = [&](int id, int Player::* field) {
                if (id <= 0) return;
                auto& p = players[id];
                if (now-p.at > .5) ++(p.*field);
            };
            if (killer != victim) count(killer,&Player::kills);
            count(victim,&Player::deaths);
        }

        // "%n\t 7\t  2\t  77.0%\t%p\t %l" in deathmatch, "%n\t%t\t  3\t..." elsewhere.
        void Client(int id, std::string_view name, std::string_view score, double now)
        {
            auto& p = players[id];
            if (p.name != name)
            {
                p = {};
                p.name = name;
            }
            p.seen = now;
            const auto h = score.empty() ? 0 : std::hash<std::string_view>{}(score);
            if (h == p.text) return;
            p.text = h;
            int k, d;
            char copy[256];
            std::snprintf(copy,sizeof(copy),"%.*s",int(score.size()),score.data());
            if (std::sscanf(copy,"%%n %d %d",&k,&d) != 2) return;
            p.kills = k;
            p.deaths = d;
            p.at = now;
            synced = true;
        }

        // Call after every connected client went through Client().
        void Depart(double now)
        {
            std::erase_if(players,[&](const auto& p) { return p.second.seen < now; });
        }

        // A player's own count is only known once the server has sent the
        // score list, or if it reports every kill and this client saw them all.
        bool Counted(int id) const
        {
            const auto p = players.find(id);
            return p != players.end() && (p->second.at >= 0 || (fresh && kills));
        }

        struct Standings { int rank = 0, count = 0; const Player* leader = nullptr; bool known = false; };
        Standings Rank(int id) const
        {
            Standings s;
            s.known = synced || (fresh && kills);
            const auto me = players.find(id);
            auto above = [](const Player& a, const Player& b) {
                return a.Ratio() != b.Ratio() ? a.Ratio() > b.Ratio() : a.kills > b.kills;
            };
            s.rank = 1;
            for (const auto& [key,p] : players)
            {
                if (p.name.empty()) continue;
                ++s.count;
                if (!s.leader || above(p,*s.leader)) s.leader = &p;
                if (me != players.end() && above(p,me->second)) ++s.rank;
            }
            return s;
        }

    private:
        std::string folder, briefing;
        Mode guess = Unknown;
        std::array<std::array<size_t,lines>,maxTeams+1> hashes{}; // observers first
        std::array<int,maxTeams> last{};
        std::array<bool,maxTeams> had{};
        bool pending = false;  // the engine still holds the last mission's texts
        bool started = false;
        double begun = 0;

        // The engine empties the texts of every team when it adds the teams of
        // a new mission, so whatever is there now was sent for this one.
        // ponytail: it doesn't empty the observers' lines. An observer who
        // gets the same line twice in a row misses it until it changes.
        void Loaded()
        {
            if (!pending) return;
            pending = false;
            for (int i = 1; i <= maxTeams; ++i) hashes[i].fill(0);
            had.fill(false);
        }

        bool Ticking() const { return kind.goal == CaptureHold || kind.goal == FindRetrieve; }

        void Update()
        {
            kind = Classify(folder,briefing,teamCount);
            if (kind.goal == Unknown && kind.mode == Unknown && guess != Unknown)
                kind = {teamCount > 2 ? MultipleTeam : guess,guess};
            else if (kind.mode == MultipleTeam && kind.goal == Unknown) kind.goal = guess;
        }

        // A custom map often has no description on this PC. Its first objective
        // or flag message still identifies the rules.
        void Evidence(Mode found)
        {
            if (kind.goal != Unknown || kind.mode == Training || guess != Unknown) return;
            guess = found;
            Update();
        }

        void Stale() { for (auto& t : teams) t.stale = true; }

        int Taker(std::string_view who, int loser) const
        {
            if (who == "You" && own >= 0) return own;
            if (teamCount == 2 && loser >= 0) return loser ^ 1;
            return teamOf(who);
        }

        Objective& At(Objective::Type type, std::string_view name, int team = Unseen)
        {
            name = Trim(name);
            for (auto& o : objectives)
                if (o.type == type && o.name == name && (type != Objective::Target || o.team == team)) return o;
            Objective o;
            o.type = type;
            o.name = name;
            o.team = team;
            // Bound what a server can make this client store.
            if (objectives.size() >= lines) objectives.pop_back();
            objectives.push_back(std::move(o));
            return objectives.back();
        }

        void Hold(Objective::Type type, std::string_view name, int team, double now)
        {
            auto& o = At(type,name);
            o.state = Objective::Held;
            o.team = team;
            o.carrier.clear();
            o.since = now;
            Evidence(type == Objective::Tower ? CaptureHold : FindRetrieve);
        }

        void Loose(std::string_view name, Objective::State state, std::string_view carrier, double now)
        {
            auto& o = At(Objective::Flag,name);
            o.state = state;
            o.team = state == Objective::Carried ? Taker(carrier,Unseen) : Nobody;
            o.carrier = carrier;
            o.since = now;
            Evidence(FindRetrieve);
        }

        // "Blood Eagle: 4, Diamond Sword: 2", every 40 seconds in team deathmatch.
        bool Totals(std::string_view s, double now)
        {
            std::array<int,maxTeams> values{};
            if (teamCount < 2) return false;
            for (int i = 0; i < teamCount; ++i)
            {
                if (i && !Strip(s,", ")) return false;
                if (teams[i].name.empty() || !Strip(s,teams[i].name) || !Strip(s,": ")) return false;
                size_t n = 0;
                while (n < s.size() && (std::isdigit(static_cast<unsigned char>(s[n])) || s[n] == '-' || s[n] == '.')) ++n;
                if (!n) return false;
                values[i] = int(std::floor(std::atof(std::string(s.substr(0,n)).c_str())));
                s.remove_prefix(n);
            }
            for (int i = 0; i < teamCount; ++i) Score(i,values[i],now);
            return true;
        }

        void Line(std::string_view s, double now)
        {
            std::string icon, plain;
            for (size_t i = 0; i < s.size(); ++i)
            {
                if (s[i] != '<') { plain += s[i] == '\n' ? ' ' : s[i]; continue; }
                const auto close = s.find('>',i);
                if (close == s.npos) break;
                if (s[i+1] == 'B' && icon.empty()) icon = s.substr(i+2,close-i-2);
                i = close;
            }
            std::string_view line = Trim(plain), a, b, c;
            if (icon.empty())
            {
                line = Trim(line,"- \t");
                if (Split(line," point",a,b) && b.find("needed to win the mission") != b.npos)
                    limit = std::atoi(std::string(a).c_str());
                if (Strip(line,"Team ") && Split(line," score = ",a,b,true) && Find(a) >= 0)
                    Score(Find(a),int(std::floor(std::atof(std::string(b).c_str()))),now);
                return;
            }
            if (line.ends_with('.')) line.remove_suffix(1);
            if (icon.starts_with("tower")) return Tower(line,now);
            if (icon.starts_with("item_")) return Target(line);
            if (icon.starts_with("flag_")) return FlagLine(line,now);
        }

        void Owner(Objective::Type type, std::string_view name, int team, double now)
        {
            listed = true;
            if (team != Nobody) return Hold(type,name,team,now);
            auto& o = At(type,name);
            o.state = Objective::Home;
            o.team = Nobody;
            o.carrier.clear();
            Evidence(type == Objective::Tower ? CaptureHold : FindRetrieve);
        }

        void Tower(std::string_view s, double now)
        {
            std::string_view a, b, c;
            constexpr auto T = Objective::Tower;
            if (Split(s," to gain ",a,b,true) || Split(s," to retain ",a,b,true)) s = a;
            if (Strip(s,"Claim and defend ") || Strip(s,"Claim ") || Strip(s,"No team claimed "))
                return Owner(T,s,Nobody,now);
            if (Split(s," has not been claimed",a,b)) return Owner(T,a,Nobody,now);
            if ((Strip(s,"Defend ") || Strip(s,"Your team finished the mission in control of ")) && own >= 0)
                return Owner(T,s,own,now);
            if (Strip(s,"Capture ") && Split(s," from the ",a,b,true) && b.ends_with(" team"))
            {
                if (Find(b.substr(0,b.size()-5)) >= 0) Owner(T,a,Find(b.substr(0,b.size()-5)),now);
                return;
            }
            if (Strip(s,"The ") && (Split(s," team is in control of the ",a,b) ||
                Split(s," team finished the mission in control of ",a,b)) && Find(a) >= 0)
                Owner(T,b,Find(a),now);
        }

        void Destructible(std::string_view name, int team, bool destroyed)
        {
            if (team < 0) return;
            listed = true;
            At(Objective::Target,name,team).state = destroyed ? Objective::Destroyed : Objective::Held;
            Evidence(DefendDestroy);
        }

        void Target(std::string_view s)
        {
            std::string_view a, b;
            if (own >= 0)
            {
                if (Strip(s,"Defend ") || Strip(s,"Your team successfully defended ")) return Destructible(s,own,false);
                if (Strip(s,"Your team failed to defend ")) return Destructible(s,own,true);
            }
            const bool missed = Strip(s,"Your team failed to destroy ");
            if (missed || Strip(s,"Destroy "))
            {
                if (!Split(s," objective, ",a,b)) return;
                if (const auto at = b.rfind('('); !missed && at != b.npos) b = b.substr(0,at);
                return Destructible(b,Find(a),false);
            }
            if (Split(s," must defend the ",a,b) && b.ends_with(" objective"))
                return Destructible(b.substr(0,b.size()-10),Find(a),false);
            // "Your team successfully destroyed the T X objective" and, for
            // everyone else, "T team destroyed the T2 X objective".
            if (Split(s," destroyed the ",a,b) && b.ends_with(" objective"))
                for (int i = 0; i < teamCount; ++i)
                {
                    auto name = b.substr(0,b.size()-10);
                    if (!teams[i].name.empty() && Strip(name,teams[i].name) && Strip(name," "))
                        return Destructible(name,i,true);
                }
        }

        void FlagLine(std::string_view s, double now)
        {
            std::string_view a, b, c;
            constexpr auto F = Objective::Flag;
            auto team = [&](std::string_view t) { return t.ends_with(" flag") ? Find(t.substr(0,t.size()-5)) : int(Unseen); };
            // Team flags
            if (Strip(s,"Return your flag to base"))
            {
                if (own < 0) return;
                if (Split(s,"(carried by ",a,b) && b.ends_with(')'))
                    return Flag(own,Team::Carried,b.substr(0,b.size()-1),now);
                return Dropped(own);
            }
            if (s.starts_with("Defend your flag")) { if (own >= 0) Flag(own,Team::Home,{},now); return; }
            if (Split(s," and touch it to ",a,b))
            {
                const bool home = Strip(a,"Grab the ");
                if (!home && !Strip(a,"Find the ")) return;
                if (team(a) < 0) return;
                return home ? Flag(team(a),Team::Home,{},now) : Dropped(team(a));
            }
            // These two don't name the flag. It is only certain with two teams.
            if (Strip(s,"Escort friendly carrier "))
            {
                if (teamCount == 2 && own >= 0 && Split(s," to base",a,b,true)) Flag(own^1,Team::Carried,a,now);
                return;
            }
            if (Strip(s,"Waylay enemy carrier ")) return;
            if (Split(s," flag is at their base",a,b) && Strip(a,"The ") && Find(a) >= 0)
                return Flag(Find(a),Team::Home,{},now);
            if (Split(s," flag has been dropped in the field",a,b) && Strip(a,"The ") && Find(a) >= 0)
                return Dropped(Find(a));
            if (Split(s," has the ",a,b) && team(b) >= 0) return Flag(team(b),Team::Carried,a,now);

            // Named flags
            if (Strip(s,"Convey "))
            {
                if (!Split(s," to an empty flag stand. (carried by ",a,b)) return;
                return Carry(a,b.substr(0,b.size()-b.ends_with(')')),own,now);
            }
            if (Strip(s,"Waylay "))
            {
                if (Split(s," and convey ",a,b) && Split(b," to your base",b,c))
                    Carry(b,a,teamOf(a),now);
                return;
            }
            if (Strip(s,"Grab "))
            {
                if (Split(s," and convey it to ",a,b)) return Owner(F,a,Nobody,now);
                if (Split(s," from the ",a,b,true) && b.ends_with(" team") && Find(b.substr(0,b.size()-5)) >= 0)
                    Owner(F,a,Find(b.substr(0,b.size()-5)),now);
                return;
            }
            if (Strip(s,"Find ")) { if (Split(s," and convey it to ",a,b)) Lost(a); return; }
            if (Strip(s,"Defend ") || Strip(s,"Your team finished the mission in control of "))
            {
                if (own >= 0) Owner(F,s,own,now);
                return;
            }
            if (Split(s," has not been found",a,b)) return Owner(F,a,Nobody,now);
            if (Split(s," has been dropped in the field",a,b)) return Lost(a);
            if (Split(s," team has ",a,b) && Strip(a,"The ") && Find(a) >= 0) return Owner(F,b,Find(a),now);
            if (Split(s," has ",a,b)) return Carry(b,a,teamOf(a),now);
        }

        // The list says a flag is in the field, not when it was dropped.
        void Dropped(int team)
        {
            auto& t = teams[team];
            if (t.flag == Team::Field) return;
            t.flag = Team::Field;
            t.carrier.clear();
            t.dropped = 0;
            Evidence(CTF);
        }

        void Lost(std::string_view name)
        {
            listed = true;
            auto& o = At(Objective::Flag,name);
            if (o.state == Objective::Field) return;
            o.state = Objective::Field;
            o.team = Nobody;
            o.carrier.clear();
            o.since = 0;
            Evidence(FindRetrieve);
        }

        void Carry(std::string_view name, std::string_view carrier, int team, double now)
        {
            listed = true;
            auto& o = At(Objective::Flag,name);
            o.state = Objective::Carried;
            o.carrier = carrier;
            o.team = team;
            o.since = now;
            Evidence(FindRetrieve);
        }
    };
}
