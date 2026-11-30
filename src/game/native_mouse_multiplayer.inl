// Exact title menu contracts; included inside condemned2::mouse_menu.
bool MultiplayerModal(Movie& movie, Context context) {
    if (context == Context::Multiplayer)
        return Flag(movie,"_root.g_MultiMenu.m_bNoEthernetMessageBoxVisible") ||
               Flag(movie,"_root.g_MultiMenu.m_bQueryingMPAllowed");
    if (context == Context::XboxLive) {
        for (const char* flag : {"m_bIsQuerying","m_bIsQueryDialogUp","m_bIsFailedDialogUp","m_bIsJoining"})
            if (Flag(movie,std::string("_root.g_XBoxLiveMenu.")+flag)) return true;
    }
    if (context == Context::Join)
        return Flag(movie,"_global.CJoinMenu.m_bDialogActive") || Flag(movie,"_global.CJoinMenu.m_bIsFailedDialogUp");
    return false;
}

Target JoinServerRows(Movie& movie, Point point) {
    // Caller must already hold Context::Join (state19/frame139). Static state is
    // SELECT0, SEARCHING1, FILTERS2, JOINING3, EXITING4 (main.gfx6853D..68581).
    // Filters use the same root context; never inspect server rows in that mode.
    double state;
    if (!movie.Number("_global.CJoinMenu.m_State",state) || state != 0 ||
        Flag(movie,"_global.CJoinMenu.m_bDialogActive") || Flag(movie,"_global.CJoinMenu.m_bIsFailedDialogUp")) return {};
    const std::string owner="_root.g_JoinMenu";
    if (!Shown(movie,owner + ".m_mcMenu")) return {};
    double count,first,maximum;
    if (!movie.Number(owner + ".m_Fields.m_CurNumVisible",count) || count < 0 || count > 64 || count != std::floor(count) ||
        !movie.Number(owner + ".m_nFirstDisplayed",first) || first < 0 || first > 2147483647-count || first != std::floor(first) ||
        !movie.Number(owner + ".m_nMaxIndex",maximum) || maximum < 0 || maximum > 2147483647 || maximum != std::floor(maximum)) return {};
    for (int i=0; i<int(count) && first+i < maximum; ++i) {
        const std::string row=owner + ".m_Fields.m_MC." + std::to_string(i);
        for (const char* field : {"gameMode_txt","map_txt","players_txt"}) {
            // serverRef_m is original main sprite430. Use foreground text,
            // not spacingTesterLine_MC/ping art/selection-bar bounds.
            if (AuthoredText(movie,point,row,"main",430,field)) {
                Target target{row + "." + field,owner,{},int(first)+i};
                target.focus_field.clear();
                // CJoinMenu.SetIndex67462 forwards to CListBoxStack55582;
                // FillFields556FB calls HighlightField55922, which dispatches
                // CJoinMenu.HighlightField6783B (details and selection bar).
                // No updateScrollbar method exists; after_focus stays empty.
                return target;
            }
        }
    }
    return {};
}

Target FilterRows(Movie& movie, Point point, const std::string& owner, unsigned parent) {
    static constexpr Item rows[] = {{"gameMode","gameMode_txt"},{"mapName","mapName_txt"},{"ranked","ranked_txt"},
                                   {"gameMode","",36},{"mapName","",35},{"ranked","rankedLabel_Txt"}};
    // Instant Action sprite522 also has selectable labels beside its current-value summary.
    Target target=Items(movie,point,owner,owner + ".m_mcMenu",rows,parent==522 ? 6 : 3,{},"main",parent);
    // The exact CFilterScreen key37/39 handlers update native filters then
    // UpdateFields. Labels removed from runtime m_FrameLabels stay inaccessible.
    // Clicking a value advances it; hovered wheel preserves native left/right.
    if (target) { target.key=39;target.slider=true; }
    return target;
}

Target JoinFilters(Movie& movie, Point point) {
    // CJoinMenu.SetState66C83 creates this static CFilterScreen only in FILTERS2;
    // leaving FILTERS calls Term and clears the object (66A30..66A43).
    double state;
    if (!movie.Number("_global.CJoinMenu.m_State",state) || state != 2 ||
        Flag(movie,"_global.CJoinMenu.m_bDialogActive") || Flag(movie,"_global.CJoinMenu.m_bIsFailedDialogUp")) return {};
    return FilterRows(movie,point,"_global.CJoinMenu.m_FilterScreen",892);
}

Target MultiplayerSelection(Movie& movie, Point point, Context context) {
    // Exact selected-request flags suppress hover while UpdateFocus polls a
    // pending request; normal game code owns both transitions and readiness.
    if (context == Context::PlayerTeam) {
        const std::string owner="_root.player.g_MultiTeamSelect";
        if (Flag(movie,owner + ".bSelectedTeam")) return {};
        static constexpr Item rows[] = {{"team0","",2},{"team1","",3}};
        return Items(movie,point,owner,owner + ".m_mcMenu",rows,{},"player_menus",492);
    }
    if (context == Context::PlayerModel) {
        const std::string owner="_root.player.g_MultiModelSelect";
        if (Flag(movie,owner + ".bSelectedModel")) return {};
        static constexpr Item rows[] = {{"model0","model0_txt"},{"model1","model1_txt"},
                                       {"model2","model2_txt"},{"model3","model3_txt"}};
        return Items(movie,point,owner,owner + ".m_mcMenu",rows,{},"player_menus",499);
    }
    if (context == Context::PlayerLoadout) {
        const std::string owner="_root.player.g_MultiLoadoutSelect";
        if (Flag(movie,owner + ".bSelectedLoadout")) return {};
        static constexpr Item rows[] = {{"loadout0","loadout0_txt"},{"loadout1","loadout1_txt"},
                                       {"loadout2","loadout2_txt"},{"loadout3","loadout3_txt"}};
        return Items(movie,point,owner,owner + ".m_mcMenu",rows,{},"player_menus",505);
    }
    return {};
}

Target MultiplayerRows(Movie& movie, Point point, Context context) {
    if (context == Context::Multiplayer) {
        static constexpr Item rows[] = {
            {"xboxlive","Host_txt"},{"ps3internet","Host_txt"},
            {"systemlink","Join_txt"},{"ps3systemlink","Join_txt"}
        };
        return Items(movie,point,"_root.g_MultiMenu","_root.g_MultiMenu.m_mcMenu",rows,{},"main",595);
    }
    if (context == Context::XboxLive) {
        static constexpr Item rows[] = {
            {"quickmatch","option_1_Txt"},{"custommatch","option_2_Txt"},{"creatematch","option_3_Txt"},
            {"quickranked","option_1_Txt"},{"customranked","option_2_Txt"},
            {"createranked","option_3_Txt"},{"mpleaderboards","option_4_Txt"}
        };
        return Items(movie,point,"_root.g_XBoxLiveMenu","_root.g_XBoxLiveMenu.m_mcMenu",rows,{},"main",634);
    }
    if (context == Context::SystemLink) {
        static constexpr Item rows[] = {{"joinmatch","option_1_Txt"},{"creatematch","option_2_Txt"}};
        return Items(movie,point,"_root.g_SystemLinkMenu","_root.g_SystemLinkMenu.m_mcMenu",rows,{},"main",641);
    }
    if (context == Context::Ranked) {
        static constexpr Item rows[] = {{"unranked","option_1_Txt"},{"ranked","option_2_Txt"}};
        return Items(movie,point,"_root.g_RankedMenu","_root.g_RankedMenu.m_mcMenu",rows,{},"main",997);
    }
    return {};
}


// Integrate only after a strict player MenuIndex10/11/12 + Menus_m frame10 gate.
// Pass lobby_type 0/1/2 respectively; never query these owners in other states.
Target LobbyOrdinaryRows(Movie& movie, Point point, int lobby_type) {
    if (lobby_type < 0 || lobby_type > 2) return {};
    const std::string owner = lobby_type == 1 ? "_root.player.g_PostGameLobbyMenu" : "_root.player.g_LobbyMenu";
    double native_type, native_state;
    if (!movie.Number(owner + ".m_LobbyType", native_type) || native_type != lobby_type ||
        !movie.Number(owner + ".m_LobbyState", native_state) || (native_state != 0 && native_state != 1)) return {};
    for (const char* flag : {"m_bSettingsScreenEnabled", "m_bIsConfirmBoxEnabled", "m_bNotEnoughPlayersMessageBoxActive",
                             "isSelectingModel", "isSelectingWeapon", "isSelectingMap", "isExiting"})
        if (Flag(movie, owner + "." + flag)) return {};
    struct Row { Item item; const char* disabled; };
    static constexpr Row rows[] = {
        {{"launch", "launchReady_txt"}, ""}, {{"return", "launchReady_txt"}, ""},
        {{"team", "team_select_txt"}, "m_bTeamOptionDisabled"},
        {{"model", "player_model_txt"}, "m_bModelOptionDisabled"},
        {{"loadout", "player_loadout_txt"}, "m_bLoadoutOptionDisabled"},
        {{"options", "menuLabel_Options_Txt"}, "m_bOptionsOptionDisabled"},
        {{"map", "map_Txt"}, "m_bMapChangeDisabled"},
        {{"exit", "", 45}, ""}, {{"quit", "", 52}, ""}
    };
    std::vector<Item> enabled;
    for (const auto& row : rows) {
        if (row.item.depth && ((row.item.depth == 45 && lobby_type != 1) || (row.item.depth == 52 && lobby_type != 2))) continue;
        if (!*row.disabled || !Flag(movie, owner + "." + row.disabled)) enabled.push_back(row.item);
    }
    // CLobbyMenu.UpdateFocus4AB3F delegates CMenu in SELECT. The base calls the
    // virtual RespondToInput, so do not call it again or bypass its side effects.
    Target target = Items(movie, point, owner, owner + ".m_mcMenu", enabled.data(), enabled.size(), {},
                          "player_menus", lobby_type == 0 ? 777 : lobby_type == 1 ? 692 : 706);
    if (target) target.lobby_selection = true;
    return target;
}

bool FocusLobby(Movie& movie, const Target& target) {
    const auto& owner = target.owner;
    if (owner != "_root.player.g_LobbyMenu" && owner != "_root.player.g_PostGameLobbyMenu") return false;
    double state, previous;
    if (!movie.Number(owner + ".m_LobbyState", state) || !movie.Number(owner + "." + target.focus_field, previous)) return false;
    if (target.focus_field == "m_nOptionsFocusIndex") {
        if (state != 2) return false;
        if (previous == target.index) return true;
        if (movie.Set(owner + ".m_nOptionsFocusIndex", Value::Number(target.index)) && movie.Invoke(owner + ".PlayPlayerOptionFrame", {})) return true;
        movie.Set(owner + ".m_nOptionsFocusIndex", Value::Number(previous));
        movie.Invoke(owner + ".PlayPlayerOptionFrame", {});
        return false;
    }
    if (state != 0 && state != 1) return false;
    double count1, count2;
    if (!movie.Number(owner + ".m_CurNumPlayersTeam1", count1) || !movie.Number(owner + ".m_CurNumPlayersTeam2", count2) ||
        count1 < 0 || count2 < 0 || count1 + count2 > 64 || count1 != std::floor(count1) || count2 != std::floor(count2) ||
        target.index < 0 || target.index >= count1 + count2) return false;
    bool changed = false;
    if (state == 0) changed = movie.Invoke(owner + ".EnablePlayerList", {Value::Number(target.index)});
    else if (previous == target.index) changed = true;
    else changed = movie.Set(owner + ".m_nFocusIndex", Value::Number(target.index));
    const bool refreshed = changed && movie.Invoke(owner + ".UpdateCursor", {});
    double actual;
    // UpdateCursor can leave the list when a player disconnects. Do not force
    // the old player index back into the newly active ordinary selection list.
    if (!movie.Number(owner + ".m_LobbyState", actual) || actual != 1) return false;
    if (refreshed) return true;
    if (state == 0) movie.Invoke(owner + ".EnableSelectionList", {});
    else { movie.Set(owner + ".m_nFocusIndex", Value::Number(previous)); movie.Invoke(owner + ".UpdateCursor", {}); }
    return false;
}

Target LobbyPlayers(Movie& movie, Point point, const std::string& owner) {
    std::string identifier;
    double count1, count2;
    if (!movie.Text(owner + ".m_RefIdentifier", identifier) ||
        !movie.Number(owner + ".m_CurNumPlayersTeam1", count1) || !movie.Number(owner + ".m_CurNumPlayersTeam2", count2) ||
        count1 < 0 || count2 < 0 || count1 + count2 > 64 || count1 != std::floor(count1) || count2 != std::floor(count2)) return {};
    const unsigned sprite = identifier == "PlayerInfoPregame" ? 667 : identifier == "PlayerInfoPregameRanked" ? 645 :
        (identifier == "PlayerInfoPostgame" || identifier == "PlayerInfoPausegame") ? 552 : 0;
    if (!sprite) return {};
    for (int team = 0; team < 2; ++team) {
        const std::string list = owner + (team ? ".m_Team2List" : ".m_Team1List");
        const int count = int(team ? count2 : count1);
        double visible;
        if (!movie.Number(list + ".m_CurNumVisible", visible) || visible < 0 || visible > 64 || visible != std::floor(visible)) continue;
        for (int i = 0; i < std::min(count, int(visible)); ++i) {
            const std::string row = list + ".m_MC." + std::to_string(i);
            if (AuthoredText(movie, point, row, "player_menus", sprite, "name_txt")) {
                Target target{row + ".name_txt", owner, {}, i + (team ? int(count1) : 0)};
                target.lobby = true;
                return target;
            }
        }
    }
    return {};
}

Target LobbyContextRows(Movie& movie, Point point, const std::string& owner) {
    const std::string parent = owner + ".m_mcBackgroundMenu.playerContextMenus_MC";
    struct Panel { const char* name; unsigned sprite; bool host; };
    static constexpr Panel panels[] = {{"PlayerOptionsHost_m",796,true},{"PlayerOptionsHostPostGame_m",805,true},
        {"PlayerOptionsClient_m",810,false},{"PlayerOptionsClientPostGame_m",815,false}};
    double count;
    if (!movie.Number(owner + ".m_PlayerOptionLabels.length", count) || count < 1 || count > 4 || count != std::floor(count)) return {};
    for (const auto& panel : panels) {
        const std::string clip = parent + "." + panel.name;
        if (!Shown(movie, clip)) continue;
        for (int i = 0; i < int(count); ++i) {
            std::string label, leaf;
            if (!movie.Text(owner + ".m_PlayerOptionLabels." + std::to_string(i), label)) continue;
            int depth = 0;
            if (label == "return") depth = panel.host ? 37 : 23;
            else if (label == "view") depth = panel.host ? 39 : 24;
            else if (panel.host && label == "kick" && !Flag(movie,owner + ".m_bHostsKickOptionDisabled")) leaf = "kick_player_txt";
            else if (panel.host && label == "switch teams" && !Flag(movie,owner + ".m_bHostsTeamOptionDisabled")) leaf = "team_select_txt";
            else continue;
            std::string path = clip + "." + leaf;
            bool resolved = depth == 0;
            if (depth) {
                Value instance;
                if (movie.Invoke(Canonical(movie,clip) + ".getInstanceAtDepth", {Value::Number(depth-16384)}, &instance) &&
                    instance.type == 4 && (instance.text.starts_with("_root") || instance.text.starts_with("_level"))) { path = instance.text; resolved = true; }
                else path = clip + ".@depth" + std::to_string(depth);
            }
            if ((resolved && Hit(movie,path,point)) || AuthoredText(movie,point,clip,"player_menus",panel.sprite,leaf,depth)) {
                Target target{path,owner,{},i};target.focus_field = "m_nOptionsFocusIndex";target.lobby = true;
                return target;
            }
        }
    }
    return {};
}

Target LobbyCycles(Movie& movie, Point point, const std::string& owner, int lobby_type) {
    struct Cycle { const char* flag; const char* leaf; const char* arrows; };
    static constexpr Cycle cycles[] = {{"isSelectingModel","player_model_txt","lAndRModelArrows_MC"},
        {"isSelectingWeapon","player_loadout_txt","lAndRLoadoutArrows_MC"},{"isSelectingMap","map_Txt","lAndRMenuArrows_MC"}};
    const std::string menu = owner + ".m_mcMenu";
    for (const auto& cycle : cycles) {
        if (!Flag(movie,owner + "." + cycle.flag)) continue;
        const std::string arrows = menu + "." + cycle.arrows;
        if (Shown(movie,arrows)) for (int depth : {1,3}) {
            Value instance;
            if (movie.Invoke(Canonical(movie,arrows) + ".getInstanceAtDepth", {Value::Number(depth-16384)}, &instance) &&
                instance.type == 4 && (instance.text.starts_with("_root") || instance.text.starts_with("_level")) && Hit(movie,instance.text,point)) {
                Target target{instance.text,{},{},-1,depth == 1 ? 37 : 39};target.slider = true;return target;
            }
        }
        if (Hit(movie,menu + "." + cycle.leaf,point) || AuthoredText(movie,point,menu,"player_menus",lobby_type == 0 ? 777 : lobby_type == 1 ? 692 : 706,cycle.leaf)) {
            Target target{menu + "." + cycle.leaf,{},{},-1,13};target.slider = true;return target;
        }
    }
    return {};
}

Target LobbyRows(Movie& movie, Point point, int lobby_type) {
    if (lobby_type < 0 || lobby_type > 2) return {};
    const std::string owner = lobby_type == 1 ? "_root.player.g_PostGameLobbyMenu" : "_root.player.g_LobbyMenu";
    double type, state;
    if (!movie.Number(owner + ".m_LobbyType",type) || type != lobby_type || !movie.Number(owner + ".m_LobbyState",state)) return {};
    for (const char* flag : {"m_bSettingsScreenEnabled","m_bIsConfirmBoxEnabled","m_bNotEnoughPlayersMessageBoxActive","isExiting"})
        if (Flag(movie,owner + "." + flag)) return {};
    if (state == 2) return LobbyContextRows(movie,point,owner);
    if (state != 0 && state != 1) return {}; // State3 CCreateMenu is read-only; native Back remains available.
    if (Flag(movie,owner + ".isSelectingModel") || Flag(movie,owner + ".isSelectingWeapon") || Flag(movie,owner + ".isSelectingMap"))
        return state == 0 ? LobbyCycles(movie,point,owner,lobby_type) : Target{};
    if (auto target = LobbyPlayers(movie,point,owner)) return target;
    return LobbyOrdinaryRows(movie,point,lobby_type);
}

// CMultiCreateMenu is the authored root17/frame142 screen, not the legacy
// CHostMenu class. Mode navigation rebuilds its rules through SwitchGameMode.
bool FocusCreate(Movie& movie, const Target& target) {
    const std::string& owner = target.owner;
    if (owner != "_root.g_CreateMenu" || Flag(movie, owner + ".m_bIsSaving")) return false;
    const bool settings = target.focus_field == "m_menuFocus";
    const char* desired = settings ? "Settings" : "Modes";
    std::string previous_mode;
    double count, previous;
    if (!movie.Text(owner + ".menuState", previous_mode) || (previous_mode != "Modes" && previous_mode != "Settings")) return false;
    if (settings && (!movie.Number(owner + ".numOptions", count) || count < 1 || count > 64 ||
                     count != std::floor(count) || target.index < 0 || target.index >= count)) return false;
    if (!settings && (target.index < 0 || target.index > 3)) return false;
    const auto mode_key = [&] {
        const bool down = movie.Invoke(owner + ".HandleKeyDown", {Value::Number(32)});
        const bool up = movie.Invoke(owner + ".HandleKeyUp", {Value::Number(32)});
        return down && up;
    };
    const auto restore_mode = [&] {
        std::string actual;
        if (movie.Text(owner + ".menuState", actual) && actual != previous_mode) mode_key();
    };
    if (previous_mode != desired) {
        std::string actual;
        if (!mode_key() || !movie.Text(owner + ".menuState", actual) || actual != desired) { restore_mode(); return false; }
    }
    const std::string field = owner + "." + target.focus_field;
    if (!movie.Number(field, previous)) { restore_mode(); return false; }
    if (previous == target.index) return true;
    const auto refresh = [&] {
        // SwitchGameMode -> LoadData already calls ChangeOptionFocus (5EAA9).
        return settings ? movie.Invoke(owner + ".ChangeOptionFocus", {}) :
            movie.Invoke(owner + ".SwitchGameMode", {Value::Bool(false)});
    };
    if (movie.Set(field, Value::Number(target.index)) && refresh()) return true;
    movie.Set(field, Value::Number(previous));
    refresh(); restore_mode();
    return false;
}

Target CreateRows(Movie& movie, Point point) {
    const std::string owner = "_root.g_CreateMenu", menu = owner + ".m_mcMenu";
    if (Flag(movie, owner + ".m_bIsSaving")) return {};
    std::string mode;
    if (!movie.Text(owner + ".menuState", mode) || (mode != "Modes" && mode != "Settings") ||
        !movie.LiveClip(menu) || !Shown(movie, menu)) return {};
    static constexpr const char* modes[] = {"crimescene_txt", "bumrush_txt", "deathmatch_txt", "teamdeathmatch_txt"};
    for (int i = 0; i < 4; ++i) {
        if (Hit(movie, menu + "." + modes[i], point) || AuthoredText(movie, point, menu, "main", 982, modes[i])) {
            Target target{menu + "." + modes[i], owner, {}, i, 0, input::kY};
            target.create = true;
            return target; // Selecting a mode never sends A, which starts hosting.
        }
    }
    double count;
    if (!movie.Number(owner + ".numOptions", count) || count < 1 || count > 64 || count != std::floor(count)) return {};
    for (int i = 0; i < int(count); ++i) {
        const std::string row = owner + ".optionsStack.m_MC." + std::to_string(i);
        // Back removes the rows before clearing the retained options stack.
        // Resolving _target on one of those dead MovieClips crashes native GFx.
        if (!movie.LiveClip(row) || !Shown(movie, row)) continue;
        for (const char* part : {"arrow_l", "arrow_r", "name_txf", "value_txf"}) {
            if (Hit(movie, row + "." + part, point) ||
                ((std::string_view(part) == "name_txf" || std::string_view(part) == "value_txf") &&
                 AuthoredText(movie, point, row, "main", 403, part))) {
                Target target{row + "." + part, owner, {}, i, std::string_view(part) == "arrow_l" ? 37 : 39};
                target.focus_field = "m_menuFocus";
                target.slider = target.create = true;
                return target;
            }
        }
    }
    return {};
}
