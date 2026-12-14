#include "port_logic.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void select_edition(const char *id) {
#ifdef _WIN32
    assert(!_putenv_s("PORT_OPTION_EDITION", id));
#else
    assert(!setenv("PORT_OPTION_EDITION", id, 1));
#endif
}
static int parse(const char *xml, char *out, size_t capacity) {
    return prey_save_meta_level(xml, strlen(xml), out, capacity);
}
int main(void) {
    char out[128];
    const char *moon="<Metadata level=\"campaign/whiplash/crater\"/>";
    select_edition("base");
    assert(!parse(moon,out,sizeof out) && !out[0]);
    assert(!parse("<Metadata level=\"Mooncrash/Crater\"/>",out,sizeof out));
    assert(parse("<Metadata level=\"campaign/research/lobby\"/>",out,sizeof out));
    select_edition("whiplash");
    assert(parse(moon,out,sizeof out));
    assert(!strcmp(out,"campaign/whiplash/crater"));
    assert(parse("<Metadata level=\"Whiplash/ChallengeModeReadyRoom\"/>",out,sizeof out));
    assert(parse("<Metadata level=\"Mooncrash/Crater\"/>",out,sizeof out));
    assert(!parse("<Metadata level=\"../Whiplash/Crater\"/>",out,sizeof out));
    assert(!parse("<Metadata level=\"Whiplash/Crater;exec\"/>",out,sizeof out));
    assert(!parse(moon,out,4));
    assert(!parse("<Metadata level=\"Whiplash/Crater",out,sizeof out));
    select_edition("base");
    assert(!parse(moon,out,sizeof out));
    return 0;
}
