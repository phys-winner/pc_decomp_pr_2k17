#include "../android/host/prey_aasink_buffer.h"
#include <assert.h>

int main(void) {
    int actual = aas_buffer_request(0, 192, 1536, 1);
    assert(actual == 384);
    for (int event = 1; event <= 6; ++event) {
        actual = aas_buffer_request(actual, 192, 1536, 0);
        assert(actual == 384 + event * 192);
    }
    assert(!aas_buffer_request(actual, 192, 8192, 0));
    assert(aas_buffer_request(768, 192, 1536, 1) == 768);
    assert(aas_buffer_request(768, 192, 640, 1) == 640);
    assert(aas_buffer_request(510, 192, 640, 0) == 640);
    assert(aas_buffer_request(0, 1024, 4096, 1) == 1536);
    assert(!aas_buffer_request(0, 0, 1536, 1));
    assert(!aas_buffer_request(0, 192, -1, 1));
    return 0;
}
