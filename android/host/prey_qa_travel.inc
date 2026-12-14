/* Base retail transition path: ArkLevelTransitionDoor update at 0x1813CE643
 * -> IGameFramework+0x2a8 -> 0x1805C8A80 -> scheduled EndLevel.
 * Mission:LoadNextLevel+0x480 wraps the same scheduler via 0x1805C8A40.
 * Resolve all user text against shipped data. No arbitrary console text or
 * remembered guest pointers survive a load. Phone validation is still required. */
typedef struct { const char *level, *path, *label, *location, *entries; } QaDestination;
static const QaDestination qa_destinations[] = {
    {"EndGame", "campaign/endgame", "EndGame", "", ""},
    {"CargoBay", "campaign/engineering/cargobay", "Cargo Bay", "15659330456296333985", "From_ZeroG_UtilityTunnels|From_LifeSupport|From_CargoBayGate2|From_ExteriorGate1|From_CargoBayGate1|From_ExteriorGate2"},
    {"LifeSupport", "campaign/engineering/lifesupport", "Life Support", "4349723564895209499", "From_PowerSource|From_Lobby|From_CargoBay"},
    {"PowerSource", "campaign/engineering/powersource", "Power Plant", "6732635291182790112", "From_Exterior|From_LifeSupport"},
    {"Arboretum", "campaign/executive/arboretum", "Arboretum", "1713490239386284818", "From_Exterior|From_Bridge|From_ZeroG_UtilityTunnels|From_CorporateIT|From_CrewFacilities|From_Lobby"},
    {"Bridge", "campaign/executive/bridge", "Talos I Bridge", "844024417275035158", "From_Arboretum"},
    {"CorporateIT", "campaign/executive/corporateit", "Deep Storage", "1713490239377738413", "From_Arboretum"},
    {"CrewFacilities", "campaign/executive/crewfacilities", "Crew Quarters", "844024417252490146", "From_Arboretum"},
    {"PlayerGenderSelect", "campaign/playergenderselect", "PlayerGenderSelect", "", ""},
    {"Lobby", "campaign/research/lobby", "Lobby", "1713490239377285936", "From_Prototype|From_Cheat2|From_Arboretum|From_Psychotronics|From_LifeSupport|From_Cheat1|From_ShuttleBay|From_Apartment"},
    {"Prototype", "campaign/research/prototype", "Hardware Labs", "844024417263019221", "From_Lobby|From_Exterior"},
    {"Psychotronics", "campaign/research/psychotronics", "Psychotronics", "11824555372632688907", "From_Exterior|From_ZeroG_UtilityTunnels|From_Lobby"},
    {"ShuttleBay", "campaign/research/shuttlebay", "Shuttle Bay", "1713490239386284988", "From_Lobby|From_ZeroG_UtilityTunnels|From_Exterior"},
    {"SimulationLabs", "campaign/research/simulationlabs", "Your Apartment", "12889009724983807463", "From_Nowhere|From_Lobby"},
    {"ZeroG_UtilityTunnels", "campaign/research/zerog_utilitytunnels", "G.U.T.S.", "4349723564886052417", "From_Psychotronics|From_Arboretum|From_ShuttleBay|From_CargoBay"},
    {"Exterior", "campaign/station/exterior", "Talos I Exterior", "1713490239386284337", "From_ShuttleBay|From_CargoBayGate2|From_Arboretum|From_CorporateIT|From_PowerSource|From_CargoBayGate1|From_Prototype|From_Psychotronics"},
};
_Static_assert(sizeof qa_destinations / sizeof *qa_destinations == CHEAT_COUNT - TRAVEL_FIRST,
               "travel UI and native catalog must agree");
static int qa_name_equal(const char *a, const char *b) {
    /* Accept GUTS, Deep Storage, and their engine names without escaping text. */
    for (;;) {
        while (*a == ' ' || *a == '.' || *a == '_' || *a == '-') ++a;
        while (*b == ' ' || *b == '.' || *b == '_' || *b == '-') ++b;
        unsigned ca = (unsigned char)*a, cb = (unsigned char)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return 0;
        if (!ca) return 1;
        ++a; ++b;
    }
}
static const QaDestination *qa_destination(const char *name) {
    for (unsigned i = 0; i < sizeof qa_destinations / sizeof *qa_destinations; ++i) {
        const QaDestination *d = qa_destinations + i;
        if (qa_name_equal(name, d->level) || qa_name_equal(name, d->path) ||
            qa_name_equal(name, d->label) || (*d->location && !strcmp(name, d->location))) return d;
    }
    if (qa_name_equal(name, "Neuromod") || qa_name_equal(name, "Neuromod Division"))
        return qa_destination("SimulationLabs");
    if (qa_name_equal(name, "Exterior")) return qa_destination("campaign/station/exterior");
    return NULL;
}
static int qa_entry(const QaDestination *d, const char *name, char out[96]) {
    const char *p = d->entries;
    while (*p) {
        const char *end = strchr(p, '|');
        size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n < 96) {
            char entry[96]; memcpy(entry, p, n); entry[n] = 0;
            if (qa_name_equal(name, entry)) { memcpy(out, entry, n + 1); return 1; }
        }
        p += n; if (*p) ++p;
    }
    return 0;
}
static const char *qa_level_name(CPU *cpu, uint64_t framework) {
    uint64_t levels = invoke(cpu, framework, 0xb8, 0, NULL);
    uint64_t level = invoke(cpu, levels, 0x80, 0, NULL);
    uint64_t info = invoke(cpu, level, 0x10, 0, NULL);
    return (const char *)(uintptr_t)invoke(cpu, info, 8, 0, NULL);
}
static void qa_default_entry(const QaDestination *d, const char *leaf, char entry[96]) {
    const char *special = NULL;
    if (qa_name_equal(leaf, "CargoBay") && qa_name_equal(d->level, "Exterior")) special = "From_CargoBayGate1";
    if ((qa_name_equal(leaf, "Exterior") || qa_name_equal(leaf, "CargoBay")) &&
        qa_name_equal(d->level, "CargoBay")) special = "From_ExteriorGate1";
    if (qa_name_equal(leaf, "SimulationLabs")) special = "From_Apartment";
    char from[96]; snprintf(from, sizeof from, "From_%s", leaf);
    if ((special && qa_entry(d, special, entry)) || qa_entry(d, from, entry)) return;
    size_t len = strcspn(d->entries, "|");
    memcpy(entry, d->entries, len); entry[len] = 0;
}
static int qa_travel(CPU *cpu, uint64_t console, const char *request) {
    if (!prey_edition_is_base()) {
        fprintf(stderr, "PREY_QA_TRAVEL rejected=edition\n"); return 0;
    }
    size_t n = strlen(request);
    if (!n || n >= 96) return 0;
    char name[96]; memcpy(name, request, n + 1);
    char *entry_arg = strchr(name, ',');
    if (entry_arg) *entry_arg++ = 0;
    const QaDestination *d = qa_destination(name);
    char entry[96] = {0};
    if (!d || (entry_arg && !qa_entry(d, entry_arg, entry))) {
        fprintf(stderr, "PREY_QA_TRAVEL rejected=destination-or-entry\n"); return 0;
    }
    uint64_t framework = invoke(cpu, rd64(prey_edition()->addresses.game),
                                prey_edition()->offsets.game_framework, 0, NULL);
    /* Fail closed if a different DLL/ABI supplies this framework. */
    if (virtual_method(framework, 0x2a8) != UINT64_C(0x1805C8A80)) {
        fprintf(stderr, "PREY_QA_TRAVEL rejected=framework\n"); return 0;
    }
    const char *current = qa_level_name(cpu, framework);
    if (!current || !*current) return 0;
    if (rd8(framework + 0x6d2)) {
        fprintf(stderr, "PREY_QA_TRAVEL rejected=busy\n"); return 0;
    }
    const char *leaf = strrchr(current, '/'); leaf = leaf ? leaf + 1 : current;
    if (!entry_arg) qa_default_entry(d, leaf, entry);
    uint64_t system = settings_system(console);
    if (virtual_method(system, prey_edition()->offsets.system_is_dev) != prey_edition()->addresses.is_dev_mode)
        return 0;
    int temporary_dev = begin_cheat(cpu, system, TRAVEL_FIRST);
    /* The same global token is read by Ark:SpawnAtTravelDest on arrival.
     * Maps without named destinations retain the retail initial-spawn path. */
    char command[256];
    snprintf(command, sizeof command,
             "#GameToken.SetToken('GT_Global.LevelTransition.LevelTransitionDestination','%s')", entry);
    method(cpu, console, 0x120, command, NULL);
    method(cpu, framework, 0x2a8, d->path, NULL);
    if (temporary_dev) call_guest(cpu, prey_edition()->addresses.set_dev_mode, system, 0, NULL);
    atomic_store(&world_frame, 0);
    fprintf(stderr, "PREY_QA_TRAVEL queued level=%s entry=%s\n", d->path, entry);
    return 1;
}
static int qa_travel_poll(CPU *cpu, uint64_t console) {
    if (!qa_travel_profile()) return 0;
    uint64_t now = monotonic_ms();
    char request[PROP_VALUE_MAX] = {0};
    pthread_mutex_lock(&state_lock);
    if (!qa_travel_world || now < qa_travel_next_poll) {
        pthread_mutex_unlock(&state_lock); return 0;
    }
    qa_travel_next_poll = now + 500;
    __system_property_get("debug.prey.qa_travel", request);
    int changed = strcmp(request, qa_travel_consumed) != 0;
    memcpy(qa_travel_consumed, request, strlen(request) + 1);
    pthread_mutex_unlock(&state_lock);
    if (!changed || !*request) return 0;
    return qa_travel(cpu, console, request);
}
