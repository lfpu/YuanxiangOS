#ifndef YUANXIANGOS_SSH_KEX_H
#define YUANXIANGOS_SSH_KEX_H

#include "wire.h"

namespace YuanxiangOS::SSH {

struct KexProposal {
    View algorithms[10];
    bool first_packet_follows;
};

// Parse a complete SSH_MSG_KEXINIT payload, including message number.
bool parse_kexinit(View payload, KexProposal& proposal);
bool build_kexinit(Writer& writer, View cookie);
bool negotiate(const KexProposal& client, bool& discard_guessed_packet);

}
#endif
