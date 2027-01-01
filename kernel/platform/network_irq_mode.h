#ifndef YUANXIANGOS_PLATFORM_NETWORK_IRQ_MODE_H
#define YUANXIANGOS_PLATFORM_NETWORK_IRQ_MODE_H

namespace YuanxiangOS::Platform {

enum class NetworkIrqMode { Poll, Intx, Msix, Invalid };

// Missing option retains the established polling backend. Conflicting,
// repeated or unknown requests never enable hardware interrupts.
inline NetworkIrqMode parse_network_irq_mode(const char* command_line) {
    if (!command_line) return NetworkIrqMode::Poll;
    constexpr char prefix[] = "yuanxiangos.netirq=";
    bool seen = false;
    NetworkIrqMode mode = NetworkIrqMode::Poll;
    while (*command_line) {
        while (*command_line == ' ' || *command_line == '\t') ++command_line;
        if (!*command_line) break;
        const char* start = command_line;
        while (*command_line && *command_line != ' ' && *command_line != '\t') ++command_line;
        const auto length = command_line - start;
        constexpr unsigned prefix_length = sizeof(prefix) - 1;
        if (length < prefix_length) continue;
        unsigned i = 0;
        while (i < prefix_length && start[i] == prefix[i]) ++i;
        if (i != prefix_length) continue;
        if (seen) return NetworkIrqMode::Invalid;
        seen = true;
        const char* value = start + prefix_length;
        if (length == prefix_length + 4 && value[0] == 'i' && value[1] == 'n' && value[2] == 't' && value[3] == 'x') mode = NetworkIrqMode::Intx;
        else if (length == prefix_length + 4 && value[0] == 'p' && value[1] == 'o' && value[2] == 'l' && value[3] == 'l') mode = NetworkIrqMode::Poll;
        else if (length == prefix_length + 4 && value[0] == 'm' && value[1] == 's' && value[2] == 'i' && value[3] == 'x') mode = NetworkIrqMode::Msix;
        else return NetworkIrqMode::Invalid;
    }
    return mode;
}

}
#endif
