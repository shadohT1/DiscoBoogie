// cl /nologo /EHsc /std:c++20 /W4 /I.. hud_match_test.cpp && hud_match_test [missions.tsv]
// Every line and message below is the exact wording in the stock 1.40 server scripts.
#include "../hud_match.hpp"
#include <fstream>
#include <iostream>
using namespace hud::match;
static int failures = 0;
#define CHECK(x) do { if (!(x)) { ++failures; std::printf("FAIL line %d: %s\n",__LINE__,#x); } } while (0)

static int Roster(std::string_view who)
{
    return who == "Alpha" || who == "Alpha took Two" ? 0 : who == "Bravo" ? 1 : who == "Charlie" ? 2 : Unseen;
}

static Tracker Join(const char* type, const char* text, int teams, int own, bool fresh = true)
{
    Tracker t;
    t.teamOf = Roster;
    t.Forget(fresh);
    t.Mission(type,text,"Test");
    t.Teams(teams,{"Blood Eagle","Diamond Sword","Phoenix","Star Wolf"},own);
    return t;
}

using Block = std::array<std::string_view,lines>;

static void Modes()
{
    const struct { const char *type, *text; int teams; Kind kind; } cases[] = {
        {"Capture the Flag","Mission Type: <f0> Capture The Flag\n",2,{CTF,CTF}},
        {"LT Maps","<s3><f1>Mission Type: <f0> Capture The Flag LT Style\n<f1>Planet",2,{LT,LT}},
        {"LT Maps","Mission Type: <f0> Capture the Flag\n",2,{LT,LT}},
        {"LT","",2,{LT,LT}},
        {"Balanced","Mission Type: <f0> Capture and Hold\n",2,{CaptureHold,CaptureHold}},
        {"Balanced","Mission Type: <f0> Capture the Flag\n",2,{CTF,CTF}},
        {"Open Call","Mission Type: <f0> Defend and Destroy\n",2,{DefendDestroy,DefendDestroy}},
        {"Open Call","Mission Type: <f0> Open Call\n",2,{}},
        {"Open Call 3","Mission Type: <f0> Capture the Flag LT Style\n",2,{LT,LT}},
        {"DOX's CTF MAPS","Mission Type: <f0> Capture the Flag\n",2,{CTF,CTF}},
        {"Defend and Destroy","Mission Type: <f0> Defend & Destroy\n",2,{DefendDestroy,DefendDestroy}},
        {"Defend and Destroy","Mission Type: <f0> Defend And Destroy\n",2,{DefendDestroy,DefendDestroy}},
        {"Find and Retrieve","Mission Type: <f0> Find and Retrieve\n",2,{FindRetrieve,FindRetrieve}},
        {"Deathmatch","Mission Type: <f0> Deathmatch\n",1,{Deathmatch,Deathmatch}},
        {"Deathmatch","Mission Type: <f0> Deathmatch\n",2,{TeamDeathmatch,TeamDeathmatch}},
        {"Multiple Team","Mission Type: <f0> Capture the Flag\n<f1># of Teams: <f0> 4",4,{MultipleTeam,CTF}},
        {"Multiple Team","Mission Type: <f0> Capture and Hold\n<f1># of Teams: <f0> 2",3,{MultipleTeam,CaptureHold}},
        {"Training","Mission Type: <f0> Training\n",1,{Training,Unknown}},
        {"Trabbit","",2,{TeamRabbit,TeamRabbit}}, {"Rabbit","",1,{Rabbit,Rabbit}},
        {"","",2,{}}, {"Something new","No type line",2,{}}, {"CTF","Mission Type:",2,{CTF,CTF}}, {"CTF","Mission Type: <f0",2,{CTF,CTF}},
    };
    for (const auto& c : cases)
        if (!(Classify(c.type,c.text,c.teams) == c.kind))
            ++failures, std::printf("FAIL mode %s | %s\n",c.type,c.text);
}

static void Capture()
{
    auto t = Join("Capture and Hold","",2,1);
    CHECK(!t.listed && t.objectives.empty());
    t.Message("Alpha claimed the North Tower for the Blood Eagle team!",1);
    t.Message("You captured the North Tower from the Blood Eagle team!",2);
    t.Message("Your team has taken an objective.",2);
    CHECK(t.objectives.size() == 1 && t.objectives[0].name == "the North Tower" && t.Held(1) == 1 && t.Held(0) == 0);
    CHECK(t.teams[0].scored && t.teams[0].score == 0 && t.Current(0,2) && !t.Current(0,20));
    CHECK(!Join("Capture and Hold","",2,1,false).teams[0].scored);
    Block b{};
    b[2] = "<f1>   - 200 points needed to win the mission.";
    b[7] = "<f1>   - Team Blood Eagle score = 41.6667";
    b[8] = "<f1>   - Team Diamond Sword score = 12";
    b[10] = "<f1> <Btower_teamcontrol.png>\nDefend the North Tower to retain 5 points per minute.";
    b[11] = "<f1> <Btower_enemycontrol.png>\nCapture Bridge from the Blood Eagle team to gain 5 points per minute.";
    b[12] = "<f1> <Btowers_neutral.png>\nClaim Control to gain 5 points per minute.";
    t.Lines(b,5);
    CHECK(t.listed && t.limit == 200 && t.teams[0].score == 41 && t.teams[1].score == 12 && t.objectives.size() == 3);
    CHECK(t.Held(0) == 1 && t.Held(1) == 1 && t.objectives[2].team == Nobody);
    CHECK(t.Current(0,10) && !t.Current(0,20));
    // An unchanged line must not undo what a message said later.
    t.Message("Bravo captured Bridge from the Blood Eagle team!",30);
    t.Lines(b,31);
    CHECK(t.Held(1) == 2);
    // Another team has its own lines. On the way back the old ones of this
    // team are still in the engine and must not undo anything.
    Block other{};
    other[10] = "<f1> <Btower_teamcontrol.png>\nDefend Control to retain 5 points per minute.";
    t.Teams(2,{"Blood Eagle","Diamond Sword"},0);
    t.Lines(other,32);
    CHECK(t.Held(0) == 1 && t.Held(1) == 2);
    t.Message("Bravo captured Control from the Blood Eagle team!",33);
    t.Teams(2,{"Blood Eagle","Diamond Sword"},1);
    t.Lines(b,34);
    CHECK(t.Held(0) == 0 && t.Held(1) == 3);
    // The first match start keeps the list. A restart can't trust it.
    t.Start(40);
    CHECK(t.listed && t.objectives.size() == 3 && t.limit == 200 && t.teams[0].score == 0);
    t.Start(40.2);  // the same start, reported again
    CHECK(t.listed && t.objectives.size() == 3);
    t.Start(90);
    t.Lines(b,91);
    CHECK(!t.listed && t.objectives.empty());
    // The same mission again. Old lines are ignored until it has loaded, and
    // equal lines sent after that are new.
    t.Forget(true,100);
    t.Lines(b,101);
    CHECK(t.objectives.empty());
    t.Mission("Capture and Hold","","Test");
    t.Lines(b,102);
    CHECK(t.objectives.size() == 3 && t.listed);
    // Observers get their own wording.
    auto o = Join("Capture and Hold","",2,-1);
    Block v{};
    v[10] = "<f1> <Btower_teamcontrol.png>\nThe Diamond Sword team is in control of the Bridge.";
    v[11] = "<f1> <Btowers_neutral.png>\nControl has not been claimed.";
    o.Lines(v,1);
    CHECK(o.Held(1) == 1 && o.objectives.size() == 2 && o.Ours() == 0 && o.Theirs() == 1);
    o.Reset(true);
    CHECK(o.objectives.empty() && o.kind.mode == CaptureHold && o.teams[0].name == "Blood Eagle");
}

static void Destroy()
{
    auto t = Join("Defend and Destroy","Mission Type: <f0> Defend & Destroy\n",2,0);
    Block b{};
    b[10] = "<f1> <Bitem_ok.png>\nDefend Main Generator.";
    b[11] = "<f1> <Bitem_damaged.png>\nDestroy Diamond Sword objective, Main Generator(10 points).";
    b[12] = "<f1> <Bitem_ok.png>\nYour team successfully destroyed the Diamond Sword Solar Panel objective.";
    b[13] = "<f1> <Bitem_damaged.png>\nYour team failed to defend Radar";
    b[14] = "<f1> <Btower_teamcontrol.png>\nDefend Bridge to retain 5 points.";
    t.Lines(b,1);
    CHECK(t.objectives.size() == 5 && t.Standing(0) == std::pair(1,2) && t.Standing(1) == std::pair(1,2) && t.Held(0) == 1);
    t.Score(0,10,1);
    t.Message("Diamond Sword objective Main Generator destroyed.",2);
    CHECK(t.Standing(1) == std::pair(0,2) && t.Standing(0) == std::pair(1,2) && !t.Current(0,2));
    t.Score(0,20,3);
    CHECK(t.Current(0,500));
    auto o = Join("Defend and Destroy","",2,-1);
    Block v{};
    v[10] = "<f1> <Bitem_ok.png>\nBlood Eagle must defend the Main Generator objective.";
    v[11] = "<f1> <Bitem_ok.png>\nBlood Eagle team destroyed the Diamond Sword Radar objective.";
    o.Lines(v,1);
    CHECK(o.Standing(0) == std::pair(1,1) && o.Standing(1) == std::pair(0,1));
}

static void Retrieve()
{
    auto t = Join("Find and Retrieve","",2,0);
    Block b{};
    b[10] = "<f1> <Bflag_neutral.png>\nGrab One and convey it to an empty flag stand.";
    b[11] = "<f1> <Bflag_atbase.png>\nDefend Two.";
    b[12] = "<f1> <Bflag_enemycaptured.png>\nWaylay Bravo and convey Three to your base.";
    b[13] = "<f1> <Bflag_notatbase.png>\nFind Four and convey it to an empty flag stand.";
    b[14] = "<f1> <Bflag_atbase.png>\nConvey Five to an empty flag stand. (carried by Alpha)";
    b[15] = "<f1> <Bflag_enemycaptured.png>\nGrab Six from the Diamond Sword team.";
    t.Lines(b,1);
    CHECK(t.objectives.size() == 6 && t.Held(0) == 1 && t.Held(1) == 1);
    CHECK(t.objectives[2].carrier == "Bravo" && t.objectives[2].team == 1);
    CHECK(t.objectives[3].state == Objective::Field && t.objectives[4].carrier == "Alpha");
    t.Message("Bravo took Two from the Blood Eagle team.",2);
    CHECK(t.Held(0) == 0 && t.objectives[1].state == Objective::Carried && t.objectives[1].carrier == "Bravo");
    t.Message("Bravo dropped Two!",3);
    CHECK(t.objectives[1].state == Objective::Field && t.objectives[1].since == 3);
    t.Message("You took Two.",4);
    t.Message("You conveyed Two to base.",5);
    t.Message("Your team holds Two.",5);
    CHECK(t.Held(0) == 1 && t.objectives.size() == 6);
    t.Message("Bravo conveyed Three to base.",6);
    CHECK(t.Held(1) == 2);
    t.Message("Alpha didn't put Five in a flag stand in time!  It was returned to its initial position.",7);
    t.Message("Four was returned to its initial position.",7);
    t.Message("Six was not put in a flag stand in time!  It was returned to its initial position.",7);
    for (int i : {3,4,5}) CHECK(t.objectives[i].state == Objective::Home);
    t.Message("Three was returned to the Diamond Sword base.",8);
    t.Message("Two was returned to your base.",8);
    CHECK(t.Held(0) == 1 && t.Held(1) == 1 && t.objectives.size() == 6);
}

static void TeamFlags()
{
    for (const char* type : {"LT Maps","Multiple Team"})
    {
        auto t = Join(type,"Mission Type: <f0> Capture the Flag\n",type[0] == 'L' ? 2 : 4,0,false);
        CHECK(t.teams[1].flag == Team::None);
        t.Message("Alpha took the Diamond Sword flag!",1);
        CHECK(t.teams[1].flag == Team::Carried && t.teams[1].carrier == "Alpha");
        t.Message("Alpha dropped the Diamond Sword flag!",10);
        t.Message("The Diamond Sword flag was dropped in the field.",10);
        CHECK(t.teams[1].flag == Team::Field && t.teams[1].dropped == 10);
        t.Message("The Diamond Sword flag was returned to base.",57.5);
        CHECK(t.teams[1].flag == Team::Home);
        t.Message("Bravo took the Blood Eagle flag!",60);
        t.Message("Your flag was returned to base.",61);
        CHECK(t.teams[0].flag == Team::Home);
        t.Score(0,2,62);
        t.Message("You captured the Diamond Sword flag!",63);
        CHECK(t.teams[1].flag == Team::Home && !t.Current(0,63));
        Block b{};
        b[10] = "<f1> <Bflag_enemycaptured.png>\nReturn your flag to base. (carried by Bravo)";
        b[11] = "<f1> <Bflag_notatbase.png>\nFind the Diamond Sword flag and touch it to your's to score 1 points.";
        t.Lines(b,70);
        CHECK(t.teams[0].carrier == "Bravo" && t.teams[1].flag == Team::Field && t.teams[1].dropped == 0);
    }
    // Message text from a player's own name can't pass for a flag event.
    auto t = Join("LT Maps","",2,0);
    t.Message("Bravo joined team Diamond Sword.",1);
    t.Message("",1);
    t.Message("!",1);
    t.Message(" flag!",1);
    CHECK(t.teams[0].flag == Team::None && t.objectives.empty());
}

static void Duel()
{
    auto t = Join("Deathmatch","",1,0,false);
    t.Client(2049,"Alpha","",0);
    t.Client(2050,"Bravo","",0);
    t.Kill(2049,2050,1);
    CHECK(t.players[2049].kills == 1 && t.players[2050].deaths == 1 && !t.Rank(2049).known);
    t.Client(2049,"Alpha","%n\t 3\t  4\t  42.0%\t%p\t %l",10);
    t.Client(2050,"Bravo","%n\t 9\t  3\t  75.0%\t%p\t %l",10);
    t.Kill(2049,2050,10.1);  // already in the list that just arrived
    CHECK(t.players[2049].kills == 3 && t.Rank(2049).known && t.Rank(2049).rank == 2 && t.Rank(2049).leader->name == "Bravo");
    t.Kill(2049,2050,20);
    t.Kill(0,2049,21);
    CHECK(t.players[2049].kills == 4 && t.players[2049].deaths == 5 && t.players[2050].deaths == 4);
    t.Client(2050,"Charlie","",30);
    CHECK(t.players[2050].kills == 0);
    // Someone who left can't lead.
    t.Client(2049,"Alpha","%n\t 3\t  4\t  42.0%\t%p\t %l",31);
    t.Depart(31);
    CHECK(t.players.size() == 1 && t.Rank(2049).leader->name == "Alpha" && t.Counted(2049) && !t.Counted(2050));
    // Joined in progress, or a server without kill events: no count to show.
    auto q = Join("Deathmatch","",1,0,false);
    q.Client(2049,"Alpha","",0);
    CHECK(!q.Counted(2049));
    q.Kill(2049,2050,1);
    CHECK(!q.Counted(2049));

    auto s = Join("Deathmatch","",2,0);
    CHECK(s.kind.mode == TeamDeathmatch);
    s.Message("Blood Eagle: 14, Diamond Sword: 9",5);
    CHECK(s.teams[0].score == 14 && s.teams[1].score == 9);
    s.Message("Blood Eagle: 15",6);
    CHECK(s.teams[0].score == 14);
    auto m = Join("Deathmatch","",3,0);
    m.Message("Blood Eagle: 4, Diamond Sword: 9, Phoenix: 2",5);
    CHECK((m.kind == Kind{MultipleTeam,TeamDeathmatch}) && m.teams[2].score == 2 && m.Current(1,40) && !m.Current(1,60));
}

static void Transitions()
{
    // Mission info arrives after the screen opens, then the team list.
    Tracker t;
    t.teamOf = Roster;
    CHECK(t.kind.mode == Unknown);
    t.Mission("Multiple Team","Mission Type: <f0> Capture and Hold\n","TripleThreat");
    t.Teams(3,{"A","B","C"},2);
    CHECK((t.kind == Kind{MultipleTeam,CaptureHold}) && t.Ours() == 2);
    t.Message("Alpha claimed Hill for the B team!",1);
    CHECK(t.Held(1) == 1);
    // N captured X from the T team names no new owner with three teams.
    t.Message("Charlie captured Hill from the B team!",2);
    CHECK(t.Held(2) == 1);
    t.Message("Stranger captured Hill from the C team!",3);
    CHECK(t.Held(2) == 0 && t.objectives[0].team == Unseen);
    t.Forget(true);
    CHECK(t.kind.mode == Unknown && t.objectives.empty() && t.fresh);
    // Scores the engine still holds from the last mission are not news.
    t.Scores({7,3,1},{true,true,true},true,10);
    CHECK(t.teams[0].score == 0);
    t.Teams(0,{},-1);
    t.Teams(2,{"X","Y"},-1);
    t.Mission("LT Maps","","Next");
    CHECK(t.kind.mode == LT && t.teams[0].name == "X" && t.teams[0].score == 0);
    t.Scores({0,0},{false,false},false,11);
    t.Scores({1,0},{true,true},false,12);
    CHECK(t.teams[0].score == 1 && t.teams[1].score == 0 && t.teams[0].at == 12);
    t.Scores({1,0},{true,true},false,13);
    CHECK(t.teams[0].at == 12);
    t.Scores({1,0},{true,true},true,14);
    CHECK(t.teams[0].at == 14);
    // No description installed. The first event identifies the rules.
    t.Forget(false);
    t.Mission("","","custom");
    CHECK(t.kind.mode == Unknown);
    t.Flag(1,Team::Carried,"Alpha",1);
    CHECK(t.kind.mode == CTF);
    t.Mission("","","custom2");
    t.Message("Alpha claimed Hill for the X team!",1);
    CHECK(t.kind.mode == CaptureHold);
    // A list longer than the server can send stays bounded.
    for (int i = 0; i < 100; ++i) t.Message("Alpha claimed Hill "+std::to_string(i)+" for the X team!",1);
    CHECK(t.objectives.size() <= size_t(lines));
    // Training shows its objectives but no match.
    auto tr = Join("Training","Mission Type: <f0> Training\n",2,0);
    tr.Message("You claimed Tower 1 for the Blood Eagle team!",1);
    CHECK(tr.kind.mode == Training && tr.Held(0) == 1);
}

int main(int argc, char** argv)
{
    Modes(); Capture(); Destroy(); Retrieve(); TeamFlags(); Duel(); Transitions();
    if (argc > 1)
    {
        std::ifstream in(argv[1]);
        std::string line;
        std::map<std::string,int> count;
        int all = 0;
        while (std::getline(in,line))
        {
            const auto a = line.find('\t'), b = line.find('\t',a+1);
            auto text = line.substr(b+1);
            for (size_t at; (at = text.find("\\n")) != text.npos;) text.replace(at,2,"\n");
            const auto type = line.substr(a+1,b-a-1);
            const auto k = Classify(type,text,type == "Multiple Team" ? 3 : type == "Deathmatch" || type == "Training" ? 1 : 2);
            ++count[type+" -> "+titles[k.mode]+" / "+titles[k.goal]];
            ++all;
        }
        for (const auto& [name,n] : count) std::printf("%3d  %s\n",n,name.c_str());
        CHECK(all == 128);
    }
    std::printf("%d failures\n",failures);
    return failures != 0;
}
