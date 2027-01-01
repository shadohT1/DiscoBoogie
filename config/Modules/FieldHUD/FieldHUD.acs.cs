// FieldHUD for Tribes 1.40. The three groups use the regular Core/Hud.cs
// drag and save behavior. Only change the stock controls while playGui is open.
function FieldHUD::Part(%group, %name, %x, %y) {
    newObject(%name, FearGuiFormattedText, %x, %y, 32, 20);
    Hud::Add(%group, %name);
}

function FieldHUD::Set(%name, %text) {
    if ($FieldHUD::Text[%name] != %text) {
        Control::setValue(%name, %text);
        $FieldHUD::Text[%name] = %text;
    }
}

function FieldHUD::Picture(%file) {
    return "<B0,0:Modules/FieldHUD/" @ %file @ ".png>";
}

function FieldHUD::Place(%name, %fx, %fy) {
    %saved = $pref::hudPositions[%name];
    if (%saved != "" && String::findSubStr(%saved, "0 0||") != 0)
        return;
    %size = Control::getExtent("playGui");
    %box = Control::getExtent(%name);
    %hud = $Hud::Huds[%name];
    %x = floor((getWord(%size, 0) - getWord(%box, 0)) * %fx);
    %y = floor((getWord(%size, 1) - getWord(%box, 1)) * %fy);
    %hud.position = %x @ " " @ %y;
    %hud.fracPos = %fx @ " " @ %fy @ " 0";
}

// Match the width of the baked glyphs. Updating a clock or a count never
// has to move the neighboring controls, even when it gains a digit.
function FieldHUD::Number(%name, %kind, %value, %cx, %y) {
    if ($FieldHUD::Last[%name] == %value && $FieldHUD::Text[%name] != "")
        return;
    $FieldHUD::Last[%name] = %value;
    %len = String::len(%value);
    %step = (%kind == "score") ? 17 : ((%kind == "time") ? 14 : 11);
    %width = 0;
    %s = "";
    for (%k = 0; %k < %len; %k++) {
        %c = String::char(%value, %k);
        if (%c == ":") {
            %s = %s @ FieldHUD::Picture("colon");
            %width += 8;
        } else {
            %s = %s @ FieldHUD::Picture(%kind @ %c);
            %width += %step;
        }
    }
    Control::setPosition(%name, %cx - floor(%width / 2), %y);
    FieldHUD::Set(%name, %s);
}

function FieldHUD::BarsWake() {
    FieldHUD::Place("FieldHUD::Bars", 0.018, 0.965);
    $FieldHUD::Fill["FieldHUD::Health"] = -1;
    $FieldHUD::Fill["FieldHUD::Energy"] = -1;
}

function FieldHUD::Bar(%name, %value) {
    %value = floor(min(100, max(0, %value)) + 0.5);
    %width = floor(%value * 1.32 + 0.5);
    if ($FieldHUD::Fill[%name] == %width)
        return;
    $FieldHUD::Fill[%name] = %width;
    %health = %name == "FieldHUD::Health";
    %skin = %health ? ((%value <= 25) ? "critical" : "armor") : "jet";
    FieldHUD::Set(%name, FieldHUD::Picture(%skin));
    Control::setVisible(%name, %width > 0);
    if (%width > 0)
        Control::setExtent(%name, %width, 10);
    FieldHUD::Number(%name @ "Value", "n", %value, 190, %health ? 8 : 40);
}


function FieldHUD::Weapon(%desc, %icon, %ammo) {
    %id = getItemType(%desc);
    if (%id == -1)
        return;
    %i = $FieldHUD::Count;
    $FieldHUD::Id[%i] = %id;
    $FieldHUD::Name[%i] = %desc;
    $FieldHUD::Icon[%i] = %icon;
    $FieldHUD::Ammo[%i] = %ammo;
    $FieldHUD::Count++;
}

function FieldHUD::LoadWeapons() {
    $FieldHUD::Count = 0;
    FieldHUD::Weapon("Disc Launcher", "disc", "Disc");
    FieldHUD::Weapon("Chaingun", "chaingun", "Bullet");
    FieldHUD::Weapon("Grenade Launcher", "grenade", "Grenade Ammo");
    FieldHUD::Weapon("Plasma Gun", "plasma", "Plasma Bolt");
    FieldHUD::Weapon("Laser Rifle", "sniper", "");
    FieldHUD::Weapon("Blaster", "blaster", "");
    FieldHUD::Weapon("ELF Gun", "elf", "");
    FieldHUD::Weapon("Mortar", "mortar", "Mortar Ammo");
    FieldHUD::Weapon("Targeting Laser", "target", "");
    FieldHUD::Weapon("Repair Gun", "repair", "");
}

// Grow upwards from the item row. The first five rows cover stock heavy armor.
// If a tool is mounted outside those slots, keep it visible in the last row.
function FieldHUD::RackWake() {
    FieldHUD::Place("FieldHUD::Rack", 0.982, 0.96);
    FieldHUD::LoadWeapons();
    $FieldHUD::Rows = -1;
}

function FieldHUD::Inventory() {
    %mounted = getMountedItem(0);
    $FieldHUD::Weapons = "";
    %rows = 0;
    for (%i = 0; %i < $FieldHUD::Count; %i++) {
        if (getItemCount($FieldHUD::Name[%i]) > 0) {
            if (%rows < 5) {
                %list[%rows] = %i;
                %rows++;
            } else if ($FieldHUD::Id[%i] == %mounted)
                %list[4] = %i;
        }
    }
    if (%rows != $FieldHUD::Rows) {
        for (%r = 0; %r < 5; %r++) {
            Control::setVisible("FieldHUD::Slot" @ %r, %r < %rows);
            Control::setVisible("FieldHUD::Weapon" @ %r, %r < %rows);
            Control::setVisible("FieldHUD::Count" @ %r, %r < %rows);
        }
        $FieldHUD::Rows = %rows;
    }
    for (%r = 0; %r < %rows; %r++) {
        %i = %list[%rows - %r - 1];
        %on = $FieldHUD::Id[%i] == %mounted;
        %ammo = $FieldHUD::Ammo[%i];
        %y = 152 - %r * 38;
        %count = "FieldHUD::Count" @ %r;
        FieldHUD::Set("FieldHUD::Slot" @ %r, FieldHUD::Picture(%on ? "selected" : "slot"));
        if (%ammo == "") {
            if ($FieldHUD::Last[%count] != "infinite") {
                $FieldHUD::Last[%count] = "infinite";
                Control::setPosition(%count, 29, %y + 15);
                FieldHUD::Set(%count, "<B0,0:I_Infinity_on.png>");
            }
        } else
            FieldHUD::Number(%count, "n", getItemCount(%ammo), 35, %y + 9);
        %icon = $FieldHUD::Icon[%i];
        %rounds = (%ammo == "") ? -1 : $FieldHUD::Last[%count];
        $FieldHUD::Weapons = $FieldHUD::Weapons @ %icon @ " " @ %rounds @ " " @ %on @ " ";
        if (%icon == "repair")
            %picture = "<B14,5:I_repair_on.png>";
        else
            %picture = FieldHUD::Picture(%icon);
        FieldHUD::Set("FieldHUD::Weapon" @ %r, %picture);
    }
    for (%i = 0; %i < 3; %i++)
        FieldHUD::Number("FieldHUD::Qty" @ %i, "n", getItemCount($FieldHUD::Item[%i]), 39 + %i * 52, 203);
}


// Time comes from the same server update that drives the native clock.
// Use the elapsed simulation time so closing the HUD cannot pause the clock.
function FieldHUD::Time(%minutes, %seconds) {
    $FieldHUD::Start = getSimTime();
    $FieldHUD::Limit = max(0, %minutes * 60 + %seconds);
}

function FieldHUD::ResetTime() {
    FieldHUD::Time(0, 0);
}

function FieldHUD::ClockText() {
    %t = max(0, floor(getSimTime() - $FieldHUD::Start));
    if ($FieldHUD::Limit > 0)
        %t = max(0, $FieldHUD::Limit - %t);
    %m = floor(%t / 60);
    %s = %t % 60;
    return ((%m < 10) ? "0" : "") @ %m @ ":" @ ((%s < 10) ? "0" : "") @ %s;
}

// The server names the mission after the play screen has opened, and the last
// mission's type is still set until then. Ask only when the new one arrives.
function FieldHUD::SetMode(%mode) {
    if ($FieldHUD::Mode == %mode)
        return;
    $FieldHUD::Mode = %mode;
    $FieldHUD::CTF = %mode == "Capture the Flag" || %mode == "LT" || %mode == "Team Rabbit";
    for (%i = 0; %i < 2; %i++) {
        Control::setVisible("FieldHUD::Flag" @ %i, $FieldHUD::CTF);
        Control::setVisible("FieldHUD::Score" @ %i, $FieldHUD::CTF);
        %state = "FieldHUD::State" @ %i;
        FieldHUD::Set(%state, "");
        // Without the plugin, other modes get their name beside the clock.
        if (!$FieldHUD::CTF)
            Control::setPosition(%state, (%i ? 303 : 97) - 200, 14);
    }
    if (!$FieldHUD::CTF && %mode != "Unknown")
        FieldHUD::Set("FieldHUD::State0", "<jc>" @ $FieldHUD::Carrier @ %mode);
}

// "LT Maps", "Balanced" and "Open Call" are folders in the mission menu. The
// rules are in the description. hud_match.hpp has the same order of checks.
function FieldHUD::Guess(%type, %text) {
    if (%type == "Training" || %type == "Multiple Team")
        return %type;
    if (%type == "LT" || %type == "LT Maps")
        return "LT";
    if (%type == "Trabbit" || %type == "Team Rabbit")
        return "Team Rabbit";
    %at = String::findSubStr(%text, "Mission Type:");
    if (%at != -1) {
        %rules = String::getSubStr(%text, %at, 60);
        if (String::findSubStr(%rules, "LT Style") != -1)
            return "LT";
        if (String::findSubStr(%rules, "the Flag") != -1 || String::findSubStr(%rules, "The Flag") != -1)
            return "Capture the Flag";
        if (String::findSubStr(%rules, "Hold") != -1)
            return "Capture and Hold";
        if (String::findSubStr(%rules, "Destroy") != -1)
            return "Defend and Destroy";
        if (String::findSubStr(%rules, "Retrieve") != -1)
            return "Find and Retrieve";
    }
    if (%type == "CTF" || %type == "Capture the Flag")
        return "Capture the Flag";
    return (%type == "") ? "Unknown" : %type;
}

// Pass an event to the plugin. It answers with the mode, which can change
// when the first objective of an unknown map is taken.
function FieldHUD::Tell(%what, %a, %b, %c) {
    if (!isFunction("FieldHUD::Match"))
        return;
    if (!$FieldHUD::Linked) {
        $FieldHUD::Linked = true;
        if ($FieldHUD::Info)
            FieldHUD::Match("mission", $ServerMissionType, $ServerText, $ServerMission);
    }
    FieldHUD::SetMode(FieldHUD::Match(%what, %a, %b, %c));
}

function FieldHUD::Clear(%what) {
    $FieldHUD::Known[0] = false;
    $FieldHUD::Known[1] = false;
    $FieldHUD::Kills = 0;
    $FieldHUD::Deaths = 0;
    if (%what != "start") {
        $FieldHUD::Info = false;
        FieldHUD::SetMode("Unknown");
    }
    FieldHUD::Tell(%what);
}

function FieldHUD::onChange() { FieldHUD::ResetTime(); FieldHUD::Clear("change"); }
function FieldHUD::onStart() { FieldHUD::ResetTime(); FieldHUD::Clear("start"); }
function FieldHUD::onJoin() { FieldHUD::Clear("join"); }

function FieldHUD::onMission() {
    $FieldHUD::Info = true;
    FieldHUD::SetMode(FieldHUD::Guess($ServerMissionType, $ServerText));
    FieldHUD::Tell("mission", $ServerMissionType, $ServerText, $ServerMission);
}

function FieldHUD::onMessage(%msg) { FieldHUD::Tell("message", %msg); }

function FieldHUD::Flag(%what, %team, %cl) {
    $FieldHUD::Known[%team] = true;
    if ($FieldHUD::Mode == "Unknown" && !$FieldHUD::Linked)
        FieldHUD::SetMode("Capture the Flag");
    FieldHUD::Tell("flag", %what, %team, Client::getName(%cl));
}

function FieldHUD::onTaken(%team, %cl) { FieldHUD::Flag("taken", %team, %cl); }
function FieldHUD::onDropped(%team, %cl) { FieldHUD::Flag("dropped", %team, %cl); }
function FieldHUD::onHome(%team, %cl) { FieldHUD::Flag("home", %team, %cl); }

function FieldHUD::onKill(%killer, %victim) {
    %me = getManagerId();
    if (%killer == %me && %victim != %me)
        $FieldHUD::Kills++;
    if (%victim == %me)
        $FieldHUD::Deaths++;
    FieldHUD::Tell("kill", %killer, %victim);
}
function FieldHUD::onTeamKill(%killer, %victim) { FieldHUD::onKill(0, %victim); }
function FieldHUD::onSuicide(%victim) { FieldHUD::onKill(%victim, %victim); }

function FieldHUD::Side(%slot, %team) {
    %where = Team::Flag::Location(%team);
    // The two status lines are centered beneath the fixed score/flag pairs.
    // Formatted text justifies relative to the full 400 px parent.
    %state = "FieldHUD::State" @ %slot;
    %home = %where == "home";
    if ($FieldHUD::Home[%slot] != %home || $FieldHUD::Text[%state] == "") {
        $FieldHUD::Home[%slot] = %home;
        %x = %slot ? 303 : 97;
        Control::setPosition(%state, %x - (%home ? 42 : 200), 37);
    }
    if (%home) {
        $FieldHUD::Status[%slot] = "H";
        FieldHUD::Set(%state, FieldHUD::Picture("home"));
    } else if (%where == "field") {
        %drop = "DROP " @ Team::Flag::Timer(%team);
        $FieldHUD::Status[%slot] = "D" @ %drop;
        FieldHUD::Set(%state, "<jc>" @ $FieldHUD::Dropped @ %drop);
    } else {
        %carrier = String::escapeFormatting(String::getSubStr(Client::getName(%where), 0, 8));
        $FieldHUD::Status[%slot] = "P" @ %carrier;
        FieldHUD::Set(%state, "<jc>" @ $FieldHUD::Carrier @ %carrier);
    }
    // Core assumes "home" until the first flag event. Let the plugin decide
    // what is known about a match that was already running.
    if ($FieldHUD::Linked && !$FieldHUD::Known[%team])
        $FieldHUD::Status[%slot] = "U";
    %score = floor(max(0, Team::Score(%team)));
    FieldHUD::Number("FieldHUD::Score" @ %slot, "score", %score, %slot ? 291 : 109, 4);
}


// Keep the stock script controls current. Only hide them once the OpenGL
// renderer acknowledges a complete frame, including on a late plugin load.
function FieldHUD::Overlay(%enabled) {
    if ($FieldHUD::Overlay == %enabled)
        return;
    $FieldHUD::Overlay = %enabled;
    Control::setVisible("FieldHUD::Bars", !%enabled);
    Control::setVisible("FieldHUD::Rack", !%enabled);
    Control::setVisible("FieldHUD::Match", !%enabled);
}

function FieldHUD::Tick() {
    if (!$FieldHUD::Awake)
        return;
    FieldHUD::Bar("FieldHUD::Health", $Health);
    FieldHUD::Bar("FieldHUD::Energy", $Energy);
    FieldHUD::Inventory();
    %clock = FieldHUD::ClockText();
    FieldHUD::Number("FieldHUD::Timer", "time", %clock, 200, 6);
    if ($FieldHUD::CTF) {
        FieldHUD::Side(0, Team::Friendly());
        FieldHUD::Side(1, Team::Enemy());
    } else {
        // The server sends scores while its menu is open.
        if (isObject("CurServerMenu"))
            FieldHUD::Tell("menu");
        if ($FieldHUD::Mode == "Deathmatch")
            FieldHUD::Set("FieldHUD::State1", "<jc>" @ $FieldHUD::Carrier @ "Kills " @ $FieldHUD::Kills @ "  Deaths " @ $FieldHUD::Deaths);
    }
    if (isFunction("FieldHUD::Present")) {
        %data = $FieldHUD::Last["FieldHUD::HealthValue"] @ " " @ $FieldHUD::Last["FieldHUD::EnergyValue"];
        for (%n = 0; %n < 3; %n++)
            %data = %data @ " " @ $FieldHUD::Last["FieldHUD::Qty" @ %n];
        if ($FieldHUD::CTF)
            %data = %data @ " " @ $FieldHUD::Last["FieldHUD::Score0"] @ " " @ $FieldHUD::Last["FieldHUD::Score1"];
        %pos = Control::getPosition("FieldHUD::Bars") @ " " @ Control::getPosition("FieldHUD::Rack") @ " " @ Control::getPosition("FieldHUD::Match");
        %ok = FieldHUD::Present(%data, %clock, $FieldHUD::Weapons, $FieldHUD::Status[0], $FieldHUD::Status[1], %pos);
        FieldHUD::Overlay(%ok);
    }
    Schedule::Add("FieldHUD::Tick();", 0.1);
}

function FieldHUD::Hide(%name) {
    $FieldHUD::WasVisible[%name] = Control::getVisible(%name);
    Control::setVisible(%name, false);
}

function FieldHUD::Wake() {
    if ($FieldHUD::Awake)
        return;
    FieldHUD::Place("FieldHUD::Match", 0.5, 0.03);
    $FieldHUD::Awake = true;
    FieldHUD::Tick();
    FieldHUD::Hide("healthHud");
    FieldHUD::Hide("jetPackHud");
    FieldHUD::Hide("weaponHud");
    FieldHUD::Hide("clockHud");
}

function FieldHUD::Sleep() {
    if (!$FieldHUD::Awake)
        return;
    $FieldHUD::Awake = false;
    if (isFunction("FieldHUD::Present"))
        FieldHUD::Present("off");
    FieldHUD::Overlay(false);
    Schedule::Cancel("FieldHUD::Tick();");
    Control::setVisible("healthHud", $FieldHUD::WasVisible["healthHud"]);
    Control::setVisible("jetPackHud", $FieldHUD::WasVisible["jetPackHud"]);
    Control::setVisible("weaponHud", $FieldHUD::WasVisible["weaponHud"]);
    Control::setVisible("clockHud", $FieldHUD::WasVisible["clockHud"]);
}

function FieldHUD::Idle() {}

function FieldHUD::Init() {
    if ($FieldHUD::Loaded)
        return;
    $FieldHUD::Loaded = true;
    $FieldHUD::Carrier = "<f0>";
    $FieldHUD::Dropped = "<f2>";
    if (isFunction("xFont::NewTimer")) {
        $FieldHUD::Carrier = "<f:sf_white_10b.pft:F4FAFF>";
        $FieldHUD::Dropped = "<f:sf_white_10b.pft:FFCF69>";
    }

    %bars = "FieldHUD::Bars";
    Hud::New(%bars, 0, 0, 224, 66, FieldHUD::BarsWake, FieldHUD::Idle);
    FieldHUD::Part(%bars, "FieldHUD::Vitals", 0, 0);
    FieldHUD::Set("FieldHUD::Vitals", FieldHUD::Picture("vitals"));
    FieldHUD::Part(%bars, "FieldHUD::Health", 35, 12);
    FieldHUD::Part(%bars, "FieldHUD::Energy", 35, 44);
    FieldHUD::Part(%bars, "FieldHUD::HealthValue", 174, 8);
    FieldHUD::Part(%bars, "FieldHUD::EnergyValue", 174, 40);

    %rack = "FieldHUD::Rack";
    Hud::New(%rack, 0, 0, 156, 230, FieldHUD::RackWake, FieldHUD::Idle);
    for (%i = 0; %i < 5; %i++) {
        %y = 152 - %i * 38;
        FieldHUD::Part(%rack, "FieldHUD::Slot" @ %i, 0, %y);
        FieldHUD::Part(%rack, "FieldHUD::Weapon" @ %i, 79, %y + 2);
        FieldHUD::Part(%rack, "FieldHUD::Count" @ %i, 20, %y + 9);
    }
    FieldHUD::Part(%rack, "FieldHUD::Items", 0, 194);
    FieldHUD::Set("FieldHUD::Items", FieldHUD::Picture("items"));
    $FieldHUD::Item[0] = "Repair Kit";
    $FieldHUD::Item[1] = "Beacon";
    $FieldHUD::Item[2] = "Grenade";
    %image[0] = "repkit";
    %image[1] = "beacon";
    %image[2] = "gren";
    for (%i = 0; %i < 3; %i++) {
        FieldHUD::Part(%rack, "FieldHUD::Item" @ %i, 2 + %i * 52, 199);
        FieldHUD::Set("FieldHUD::Item" @ %i, FieldHUD::Picture(%image[%i]));
        FieldHUD::Part(%rack, "FieldHUD::Qty" @ %i, %i * 52 + 28, 203);
    }

    %match = "FieldHUD::Match";
    Hud::New(%match, 0, 0, 400, 60, FieldHUD::Wake, FieldHUD::Sleep);
    for (%i = 0; %i < 2; %i++) {
        FieldHUD::Part(%match, "FieldHUD::Flag" @ %i, %i ? 249 : 17, 0);
        FieldHUD::Set("FieldHUD::Flag" @ %i, FieldHUD::Picture(%i ? "wingb" : "winga"));
        FieldHUD::Part(%match, "FieldHUD::State" @ %i, %i ? 103 : -103, 37);
        FieldHUD::Part(%match, "FieldHUD::Score" @ %i, 0, 4);
    }
    FieldHUD::Part(%match, "FieldHUD::Chrono", 144, 0);
    FieldHUD::Set("FieldHUD::Chrono", FieldHUD::Picture("chrono"));
    FieldHUD::Part(%match, "FieldHUD::Timer", 0, 6);
    FieldHUD::SetMode("Unknown");

    Event::Attach(eventConnected, FieldHUD::LoadWeapons);
    Event::Attach(eventChangeMission, FieldHUD::onChange);
    Event::Attach(eventMatchStarted, FieldHUD::onStart);
    Event::Attach(eventConnectionAccepted, FieldHUD::onJoin);
    Event::Attach(eventLeaveServer, FieldHUD::onJoin);
    Event::Attach(eventMissionInfo, FieldHUD::onMission);
    Event::Attach(eventServerMessage, FieldHUD::onMessage);
    Event::Attach(eventFlagGrab, FieldHUD::onTaken);
    Event::Attach(eventFlagPickup, FieldHUD::onTaken);
    Event::Attach(eventFlagDrop, FieldHUD::onDropped);
    Event::Attach(eventFlagReturn, FieldHUD::onHome);
    Event::Attach(eventFlagCap, FieldHUD::onHome);
    Event::Attach(eventClientKilled, FieldHUD::onKill);
    Event::Attach(eventClientTeamKilled, FieldHUD::onTeamKill);
    Event::Attach(eventClientSuicided, FieldHUD::onSuicide);
    Event::Attach(eventUpdateTime, FieldHUD::Time);
    Event::Attach(eventExit, FieldHUD::Sleep);
}

FieldHUD::Init();
