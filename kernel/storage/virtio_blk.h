#ifndef YUANXIANGOS_STORAGE_VIRTIO_BLK_H
#define YUANXIANGOS_STORAGE_VIRTIO_BLK_H

#include "block_device.h"
#include "read_completion.h"
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
namespace YuanxiangOS::Services::Update { class Journal; }
#endif

namespace YuanxiangOS::Storage::VirtioBlk {

// Initial modern PCI backend. Read-only policy regardless of host media.
// A later explicitly enabled implementation may provide write and flush.
// All operations execute in the single-core kernel main context.
bool initialize();
// Explicit main-context stop. Retains the logical device ID.
// Returns false if hardware quiescence or DMA reclamation cannot be confirmed.
bool stop();
bool ready();
// Main-context presence reconciliation. Retains DMA and logical identity
// when the controller disappears; never automatically rebinds a lost BDF.
void service_presence();
DeviceId device_id();
#if defined(YUANXIANGOS_UPDATE_STORAGE_FIXTURE)
// Trusted fixture supervisor only. Revoke before destroying or unbinding journal.
bool fixture_grant_update_candidate(Services::Update::Journal& journal);
void fixture_revoke_update_candidate();
#endif

#if defined(__x86_64__)
// Trusted BSP main-context asynchronous read interface. No caller buffer
// is retained across submission, scheduling, cancellation or device reset.
// A successful submission owns the single hardware queue until collection
// or cancellation followed by independently confirmed hardware completion.
using ReadTicket = ReadCompletion::Ticket;
using ReadState = ReadCompletion::State;
Result submit_read(DeviceId id, MediaGeneration media, uint64_t lba,
                   uint32_t sectors, ReadTicket& ticket);
void service_read_completion();
// Advisory bound for observing submitted or abandoned DMA completion.
uint64_t read_wake_delay_ns(uint64_t now_ns);
bool inspect_read(const ReadTicket& ticket, ReadState& state,
                  Result& result, uint32_t& bytes);
Result collect_read(const ReadTicket& ticket, void* destination,
                    uint32_t buffer_bytes);
bool cancel_read(const ReadTicket& ticket);
// Notification is a readiness hint only. Called in BSP main context after
// terminal completion publication, never from a hardware IRQ.
using ReadNotification = void (*)(const ReadTicket& ticket);
// Return the previous sink so serialized diagnostics can restore it.
ReadNotification set_read_notification(ReadNotification notification);
#if defined(YUANXIANGOS_STORAGE_IRQ_FIXTURE)
// Trusted BSP acceptance entry points, absent from deployment kernels.
bool configure_completion_irq_from_boot();
bool fixture_suppress_next_completion_irq();
bool fixture_verify_completion_irq();
#endif
#if defined(YUANXIANGOS_STORAGE_WAIT_FIXTURE)
// Diagnostic only. Suppress one request's completion observation and,
// optionally, confirmation of the subsequent real hardware reset.
bool fixture_withhold_read_completion(bool withhold_reset);
#endif
#endif

#if defined(YUANXIANGOS_PCI_CHANGE_FIXTURE) && defined(__x86_64__)
bool fixture_withhold_next_stop_confirmation();
bool fixture_inject_identity_loss(bool changed);
#endif

}
#endif
