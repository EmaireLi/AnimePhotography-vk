#pragma once
#include "app/studio_ui.h"

class StudioApp : protected StudioUI {
protected:
    bool parse_cli_options(int argc, char** argv, std::string& error);
    void run_main_loop();
    void validate_splat_preview();
    public:
    int run(int argc, char** argv);
};
