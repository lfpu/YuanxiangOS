#ifndef GRAPHOS_SSH_SERVICE_MANAGER_H
#define GRAPHOS_SSH_SERVICE_MANAGER_H
#include "../ssh_config.h"

namespace GraphOS::Net::SSHService {
enum class State : uint32_t {
    Stopped, Starting, Running, Stopping, Failed
};
struct Status {
    State state;
    uint32_t pid;
    uint16_t port;
    uint32_t exit_code;
};

// Trusted kernel main-context operations only.
// Load an explicitly provisioned deployment configuration once after boot.
// Unconfigured systems never automatically start a listener.
void initialize_deployment();
void poll_deployment();
bool deployment_configured();
bool deployment_enabled();
// Queue a request for execution in the kernel main context.
bool request_enabled(bool enabled);
bool start(const SSHConfig::Configuration& configuration);
bool stop();
void poll();
Status status();
}
#endif
