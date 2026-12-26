#include "../render_profile.h"
#include <cassert>
#include <fstream>
#include <string>
#include <unistd.h>
int main() {
    char tmp[] = "/tmp/renderer-XXXXXX";
    assert(mkdtemp(tmp));
    std::string path = std::string(tmp) + "/render_scale.txt";
    std::ofstream(path) << "shader_warmup=1\nasync_present=1\nrcas=1\nfsr1=1\nvsync=0\nscale=900\n";
    for (bool safe : {false,true,false}) {
        setenv("PS4RT_COMPAT",safe?"1":"0",1);
        read_render_profile(tmp);
        for (const char *key: {"PS4RT_SHADER_WARMUP","PS4RT_ASYNC_PRESENT","PS4RT_RCAS","PS4RT_FSR1"})
            assert(std::getenv(key) && !strcmp(std::getenv(key),safe?"0":"1"));
        assert(!strcmp(std::getenv("PS4RT_VSYNC"),safe?"1":"0"));
        assert(!strcmp(std::getenv("PS4RT_RENDER_SCALE"),"900"));
    }
    assert(!unlink(path.c_str()) && !rmdir(tmp));
    puts("PASS: normal, recovery and normal relaunch with the same profile");
}
