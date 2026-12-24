#pragma once
// A copy of everything the guest's main thread can see: its memory, registers and the host stack below it. Restoring one
// continues the guest exactly where the copy was taken, in the same process. Not a file format: it contains addresses.
#include <any>
#include <functional>
#include <memory>
#include <string>

namespace axy::guest {
struct Snapshot;
// Call on the guest's main thread from host code that holds no locks and owns nothing on its stack. Returns a second
// time, with `resumed` set, whenever the snapshot is restored. Null with `error` when other guest threads do not pause.
std::shared_ptr<Snapshot> take_snapshot(bool& resumed, std::string& error);
// Same rules for the caller. Does not return on success.
bool restore_snapshot(const std::shared_ptr<Snapshot>&, std::string& error);
size_t snapshot_bytes(const Snapshot&);

// Host-side state that belongs to the guest's (device states, clock, keys): saved and restored with every snapshot.
void add_snapshot_state(std::function<std::any()> save, std::function<void(const std::any&)> restore);

// Guest threads other than the main one stop here while a snapshot is taken or restored. Sleep() calls it.
void snapshot_checkpoint();
} // namespace axy::guest
