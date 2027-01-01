#include "config.hpp"
#include "daemon.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>

int main(int argc, char **argv) {
    std::string config_path = "/data/jailpanion/config.json";
    int port_override = 0;
    std::string data_override;

    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            config_path = argv[++i];
        } else if (std::strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port_override = std::atoi(argv[++i]);
        } else if (std::strcmp(argv[i], "--data") == 0 && i + 1 < argc) {
            data_override = argv[++i];
        } else if (std::strcmp(argv[i], "--help") == 0) {
            std::cout << "jailpaniond 0.1.1 [--config PATH] [--port N] [--data DIR]\n";
            return 0;
        }
    }

    jailpanion::Config config = jailpanion::Config::load(config_path);
    if (port_override > 0 && port_override <= 65535) config.port = port_override;
    if (!data_override.empty()) {
        config.state_path = data_override + "/state.json";
        config.ipc_socket = data_override + "/ipc.sock";
        config.pairing_token_file = data_override + "/pairing.token";
        config.backups_dir = data_override + "/backups";
        config.queue_dir = data_override + "/queue";
    }
    if (!config.save(config_path)) {
        std::cerr << "unable to write configuration: " << config_path << std::endl;
        return 1;
    }

    jailpanion::Daemon daemon(config, config_path);
    return daemon.run();
}
