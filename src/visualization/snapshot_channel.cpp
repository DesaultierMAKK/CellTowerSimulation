#include "cellsim/visualization/snapshot_channel.hpp"

#include <utility>

namespace cellsim::visualization {

void SnapshotChannel::publish(SimulationSnapshot snapshot) {
  {
    std::scoped_lock lock(mutex_);
    if (closed_) {
      return;
    }
    ++published_count_;
    latest_ = SequencedSnapshot{.sequence = published_count_, .snapshot = std::move(snapshot)};
  }
  condition_.notify_all();
}

void SnapshotChannel::close() noexcept {
  {
    std::scoped_lock lock(mutex_);
    closed_ = true;
  }
  condition_.notify_all();
}

std::optional<SequencedSnapshot> SnapshotChannel::wait_next(
    const std::uint64_t after_sequence, const std::chrono::milliseconds timeout) const {
  std::unique_lock lock(mutex_);
  static_cast<void>(condition_.wait_for(lock, timeout, [&] {
    return closed_ || (latest_.has_value() && latest_->sequence > after_sequence);
  }));
  if (latest_.has_value() && latest_->sequence > after_sequence) {
    return latest_;
  }
  return std::nullopt;
}

std::optional<SequencedSnapshot> SnapshotChannel::latest() const {
  std::scoped_lock lock(mutex_);
  return latest_;
}

std::uint64_t SnapshotChannel::published_count() const noexcept {
  std::scoped_lock lock(mutex_);
  return published_count_;
}

bool SnapshotChannel::closed() const noexcept {
  std::scoped_lock lock(mutex_);
  return closed_;
}

}  // namespace cellsim::visualization
