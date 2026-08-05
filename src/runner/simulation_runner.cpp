#include "cellsim/runner/simulation_runner.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <fstream>
#include <iomanip>
#include <limits>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>

#include "cellsim/client/mobile_client.hpp"
#include "cellsim/controller/client.hpp"
#include "cellsim/controller/server.hpp"
#include "cellsim/core/error.hpp"
#include "cellsim/model/handover.hpp"
#include "cellsim/model/signal.hpp"
#include "cellsim/tower/server.hpp"

namespace cellsim::runner {
namespace {

using Json = nlohmann::json;

struct TowerRuntime {
  model::TowerConfig config;
  std::unique_ptr<tower::TowerServer> server;
  bool faulted{};
  std::size_t maximum_active_clients{};
};

struct ClientRuntime {
  const model::ClientConfig* config{};
  std::unique_ptr<client::MobileClient> client;
  model::Position position;
  bool connected{};
  bool needs_recovery{};
  std::int64_t handover_visible_until_ms{-1};
};

struct OutputFiles {
  std::ofstream events;
  std::ofstream handovers;
  std::ofstream log;
};

core::Error runner_error(std::string message) {
  return core::make_error(core::ErrorCode::system_error, std::move(message));
}

core::Result<OutputFiles> prepare_output(const RunOptions& options) {
  std::error_code filesystem_error;
  if (std::filesystem::exists(options.output_directory, filesystem_error)) {
    if (filesystem_error) {
      return core::Result<OutputFiles>::failure(runner_error("Cannot inspect output directory"));
    }
    if (!std::filesystem::is_directory(options.output_directory, filesystem_error) ||
        filesystem_error) {
      return core::Result<OutputFiles>::failure(core::make_error(
          core::ErrorCode::invalid_argument, "Output path exists but is not a directory"));
    }
    const std::filesystem::directory_iterator first(options.output_directory, filesystem_error);
    if (filesystem_error) {
      return core::Result<OutputFiles>::failure(runner_error("Cannot inspect output directory"));
    }
    const bool nonempty = first != std::filesystem::directory_iterator();
    if (nonempty && !options.force) {
      return core::Result<OutputFiles>::failure(core::make_error(
          core::ErrorCode::invalid_argument,
          "Output directory is not empty; pass --force to replace Phase 6 artifacts"));
    }
  }
  std::filesystem::create_directories(options.output_directory, filesystem_error);
  if (filesystem_error) {
    return core::Result<OutputFiles>::failure(runner_error("Cannot create output directory"));
  }

  OutputFiles files{
      .events = std::ofstream(options.output_directory / "events.jsonl", std::ios::trunc),
      .handovers = std::ofstream(options.output_directory / "handovers.csv", std::ios::trunc),
      .log = std::ofstream(options.output_directory / "run.log", std::ios::trunc),
  };
  if (!files.events || !files.handovers || !files.log) {
    return core::Result<OutputFiles>::failure(runner_error("Cannot open output artifacts"));
  }
  files.handovers << "time_ms,client,source,target,serving_score_db,target_score_db,result,"
                     "duration_ms,failure\n";
  return core::Result<OutputFiles>::success(std::move(files));
}

void write_event(OutputFiles& files, const std::int64_t time_ms, const std::string_view level,
                 const std::string_view component, const std::string_view event,
                 const std::string_view client_id = {}, const std::string_view tower_id = {},
                 const std::string_view session_prefix = {}, const std::uint64_t sequence = 0,
                 const Json& details = Json::object()) {
  files.events << Json{{"sim_time_ms", time_ms},
                       {"level", level},
                       {"component", component},
                       {"event", event},
                       {"client_id", client_id},
                       {"tower_id", tower_id},
                       {"session_id_prefix", session_prefix},
                       {"seq", sequence},
                       {"details", details}}
                      .dump()
               << '\n';
  files.log << '[' << std::setw(6) << time_ms << " ms] " << level << ' ' << component << ' '
            << event;
  if (!client_id.empty()) {
    files.log << " client=" << client_id;
  }
  if (!tower_id.empty()) {
    files.log << " tower=" << tower_id;
  }
  files.log << '\n';
}

std::string session_prefix(const client::MobileClient& client) {
  constexpr std::size_t kPrefixLength = 12;
  return std::string(client.session_id().substr(0, kPrefixLength));
}

const controller::TowerRecord* find_tower(const std::vector<controller::TowerRecord>& towers,
                                          const std::string_view tower_id) {
  const auto iterator = std::ranges::find(
      towers, tower_id, [](const auto& tower) { return tower.registration.tower_id; });
  return iterator == towers.end() ? nullptr : &*iterator;
}

std::vector<model::TowerCandidate> make_candidates(
    const model::Position position, const std::vector<controller::TowerRecord>& towers,
    const model::RadioParameters& radio) {
  std::vector<model::TowerCandidate> candidates;
  candidates.reserve(towers.size());
  for (const controller::TowerRecord& tower : towers) {
    const auto sample = model::calculate_signal(position,
                                                {.position = tower.registration.position,
                                                 .tx_power_dbm = tower.registration.tx_power_dbm,
                                                 .capacity = tower.registration.capacity,
                                                 .active_clients = tower.active_clients,
                                                 .reserved_slots = tower.reserved_slots},
                                                radio);
    if (!sample) {
      continue;
    }
    candidates.push_back({.tower_id = tower.registration.tower_id,
                          .rsrp_dbm = sample.value().rsrp_dbm,
                          .score_db = sample.value().score_db,
                          .available = tower.status == controller::TowerStatus::live,
                          .active_clients = tower.active_clients,
                          .reserved_slots = tower.reserved_slots,
                          .capacity = tower.registration.capacity});
  }
  return candidates;
}

const model::TowerCandidate* find_candidate(const std::vector<model::TowerCandidate>& candidates,
                                            const std::string_view tower_id) {
  const auto iterator = std::ranges::find(candidates, tower_id, &model::TowerCandidate::tower_id);
  return iterator == candidates.end() ? nullptr : &*iterator;
}

core::Result<void> write_summary(const std::filesystem::path& directory,
                                 const RunSummary& summary) {
  Json towers = Json::array();
  for (const TowerRunSummary& tower : summary.towers) {
    towers.push_back({{"tower_id", tower.tower_id},
                      {"capacity", tower.capacity},
                      {"maximum_active_clients", tower.maximum_active_clients}});
  }
  const Json document{
      {"metadata", {{"format_version", 1}, {"engine_version", "1.0.0"}}},
      {"scenario", summary.scenario_name},
      {"seed", summary.seed},
      {"duration_ms", summary.duration_ms},
      {"counts",
       {{"towers", summary.tower_count},
        {"clients", summary.client_count},
        {"snapshots", summary.snapshots_published},
        {"frames_sent", summary.frames_sent},
        {"frames_acknowledged", summary.frames_acknowledged}}},
      {"sequence_integrity",
       {{"gaps", summary.sequence_gaps}, {"duplicates", summary.duplicate_sequences}}},
      {"handovers",
       {{"attempted", summary.handovers_attempted},
        {"succeeded", summary.handovers_succeeded},
        {"failed", summary.handovers_failed}}},
      {"reconnects", summary.reconnects},
      {"fatal_errors", summary.fatal_errors},
      {"interrupted", summary.interrupted},
      {"success", summary.success},
      {"per_tower", std::move(towers)},
  };
  std::ofstream output(directory / "summary.json", std::ios::trunc);
  if (!output) {
    return core::Result<void>::failure(runner_error("Cannot write summary.json"));
  }
  output << document.dump(2) << '\n';
  return core::Result<void>::success();
}

}  // namespace

class SimulationRunner::Implementation {
 public:
  Implementation(model::Scenario scenario, RunOptions options)
      : scenario_(std::move(scenario)), options_(std::move(options)) {}

  ~Implementation() {
    request_stop();
    if (worker_.joinable()) {
      worker_.join();
    }
  }

  core::Result<void> start() {
    std::scoped_lock lock(result_mutex_);
    if (running_.load() || worker_.joinable()) {
      return core::Result<void>::failure(
          core::make_error(core::ErrorCode::invalid_argument, "Simulation already started"));
    }
    stop_requested_.store(false);
    running_.store(true);
    worker_ = std::thread([this] {
      core::Result<RunSummary> result = [&] {
        try {
          return execute();
        } catch (const std::exception& exception) {
          return core::Result<RunSummary>::failure(
              runner_error("Unhandled simulation error: " + std::string(exception.what())));
        } catch (...) {
          return core::Result<RunSummary>::failure(
              runner_error("Unhandled non-standard simulation error"));
        }
      }();
      {
        std::scoped_lock result_lock(result_mutex_);
        result_.emplace(std::move(result));
      }
      running_.store(false);
      snapshots_.close();
    });
    return core::Result<void>::success();
  }

  core::Result<RunSummary> join() {
    if (worker_.joinable()) {
      worker_.join();
    }
    std::scoped_lock lock(result_mutex_);
    if (!result_.has_value()) {
      return core::Result<RunSummary>::failure(
          core::make_error(core::ErrorCode::invalid_argument, "Simulation has not started"));
    }
    if (!*result_) {
      return core::Result<RunSummary>::failure(result_->error());
    }
    return core::Result<RunSummary>::success(result_->value());
  }

  void request_stop() noexcept { stop_requested_.store(true); }

  [[nodiscard]] bool running() const noexcept { return running_.load(); }

  [[nodiscard]] visualization::SnapshotChannel& snapshots() noexcept { return snapshots_; }

 private:
  core::Result<RunSummary> execute() {
    auto prepared = prepare_output(options_);
    if (!prepared) {
      return core::Result<RunSummary>::failure(prepared.error());
    }
    OutputFiles files = std::move(prepared).value();
    RunSummary summary{.scenario_name = scenario_.simulation.name,
                       .seed = scenario_.simulation.seed,
                       .duration_ms = scenario_.simulation.duration_ms,
                       .tower_count = scenario_.towers.size(),
                       .client_count = scenario_.clients.size(),
                       .towers = {}};
    simulation_time_ms_.store(0);
    auto identifier_counter = std::make_shared<std::atomic<std::uint64_t>>(0);
    const controller::IdentifierGenerator identifiers =
        [seed = scenario_.simulation.seed, identifier_counter](const std::string_view prefix) {
          const std::uint64_t number = identifier_counter->fetch_add(1) + 1;
          std::ostringstream value;
          value << prefix << '-' << std::hex << seed << '-' << number;
          return core::Result<std::string>::success(value.str());
        };

    const auto controller_endpoint =
        net::Ipv4Endpoint::create(scenario_.controller.host, scenario_.controller.port);
    if (!controller_endpoint) {
      return core::Result<RunSummary>::failure(controller_endpoint.error());
    }
    controller::ControllerServer controller(
        {.endpoint = controller_endpoint.value(),
         .heartbeat_interval_ms = scenario_.controller.heartbeat_interval_ms,
         .heartbeat_timeout_ms = scenario_.controller.heartbeat_timeout_ms,
         .transfer_timeout_ms = scenario_.controller.transfer_timeout_ms,
         .handover_hysteresis_db = scenario_.radio.hysteresis_db,
         .maximum_connections = std::max<std::size_t>(256, scenario_.clients.size() + 64),
         .listen_backlog = 128,
         .time_provider = [this] { return simulation_time_ms_.load(); }},
        identifiers);
    const auto controller_started = controller.start();
    if (!controller_started) {
      return core::Result<RunSummary>::failure(controller_started.error());
    }

    std::vector<TowerRuntime> towers;
    std::vector<ClientRuntime> clients;
    auto stop_components = [&] {
      for (ClientRuntime& runtime : clients) {
        if (runtime.client) {
          static_cast<void>(runtime.client->close());
        }
      }
      for (TowerRuntime& runtime : towers) {
        if (runtime.server) {
          runtime.server->stop();
        }
      }
      controller.stop();
    };

    for (const model::TowerConfig& config : scenario_.towers) {
      const auto endpoint = net::Ipv4Endpoint::create(config.host, config.port);
      if (!endpoint) {
        stop_components();
        return core::Result<RunSummary>::failure(endpoint.error());
      }
      auto server = std::make_unique<tower::TowerServer>(tower::TowerServerConfig{
          .registration = {.tower_id = config.id.value(),
                           .host = config.host,
                           .port = config.port,
                           .position = config.position,
                           .tx_power_dbm = config.tx_power_dbm,
                           .capacity = config.capacity},
          .controller_endpoint = controller_endpoint.value(),
          .heartbeat_interval_ms = scenario_.controller.heartbeat_interval_ms,
          .maximum_connections = std::max<std::size_t>(128, config.capacity + 32),
          .listen_backlog = 128});
      const auto started = server->start();
      if (!started) {
        stop_components();
        return core::Result<RunSummary>::failure(started.error());
      }
      towers.push_back({.config = config,
                        .server = std::move(server),
                        .faulted = false,
                        .maximum_active_clients = 0});
      write_event(files, 0, "INFO", "tower", "tower_started", {}, config.id.value());
    }

    controller::ControllerClient observer(controller_endpoint.value());
    for (const model::ClientConfig& config : scenario_.clients) {
      auto mobile =
          std::make_unique<client::MobileClient>(config.id.value(), controller_endpoint.value());
      const auto created = mobile->create_session();
      if (!created) {
        stop_components();
        return core::Result<RunSummary>::failure(created.error());
      }
      clients.push_back({.config = &config,
                         .client = std::move(mobile),
                         .position = config.trajectory.position_at(0),
                         .connected = false,
                         .needs_recovery = false,
                         .handover_visible_until_ms = -1});
      write_event(files, 0, "INFO", "client", "session_created", config.id.value(), {},
                  session_prefix(*clients.back().client));
    }

    write_event(files, 0, "INFO", "runner", "simulation_started", {}, {}, {}, 0,
                {{"headless", options_.headless}, {"seed", scenario_.simulation.seed}});

    for (std::int64_t now = 0; now <= scenario_.simulation.duration_ms;
         now += scenario_.simulation.tick_ms) {
      simulation_time_ms_.store(now);
      if (stop_requested_.load()) {
        summary.interrupted = true;
        break;
      }
      process_faults(now, towers, files);
      for (TowerRuntime& tower : towers) {
        if (tower.server->running()) {
          static_cast<void>(tower.server->heartbeat());
        }
      }

      auto discovered = observer.discover("runner-observer", {.x_m = 0.0, .y_m = 0.0});
      if (!discovered) {
        ++summary.fatal_errors;
        write_event(files, now, "ERROR", "controller", "discovery_failed", {}, {}, {}, 0,
                    {{"message", discovered.error().message}});
        stop_components();
        summary.success = false;
        summary.snapshots_published = snapshots_.published_count();
        static_cast<void>(write_summary(options_.output_directory, summary));
        return core::Result<RunSummary>::failure(discovered.error());
      }
      std::vector<controller::TowerRecord> records = std::move(discovered).value();

      for (ClientRuntime& runtime : clients) {
        runtime.position = runtime.config->trajectory.position_at(now);
        const std::string client_id = runtime.config->id.value();
        const std::string serving(runtime.client->serving_tower_id());
        if (runtime.connected && !serving.empty() && !tower_running(towers, serving)) {
          runtime.connected = false;
          runtime.needs_recovery = true;
          write_event(files, now, "WARN", "client", "serving_tower_lost", client_id, serving,
                      session_prefix(*runtime.client), runtime.client->last_acked_seq());
        }

        std::vector<model::TowerCandidate> candidates =
            make_candidates(runtime.position, records, scenario_.radio);
        if (!runtime.connected) {
          const bool recovering = runtime.needs_recovery;
          const auto attached = attach_best(runtime, records, candidates, recovering);
          if (attached.has_value()) {
            runtime.connected = true;
            runtime.needs_recovery = false;
            if (recovering) {
              ++summary.reconnects;
            }
            write_event(files, now, "INFO", "client",
                        recovering ? "session_recovered" : "client_attached", client_id, *attached,
                        session_prefix(*runtime.client), runtime.client->last_acked_seq());
          }
        }

        if (runtime.connected) {
          handle_handover(now, runtime, records, candidates, summary, files);
        }

        if (runtime.connected && now > 0 && now % runtime.config->traffic_interval_ms == 0) {
          ++summary.frames_sent;
          auto acknowledged = runtime.client->send_data("phase6-payload");
          if (acknowledged) {
            ++summary.frames_acknowledged;
            write_event(files, now, "DEBUG", "client", "data_acknowledged", client_id,
                        runtime.client->serving_tower_id(), session_prefix(*runtime.client),
                        acknowledged.value());
          } else {
            runtime.connected = false;
            runtime.needs_recovery = true;
            write_event(files, now, "WARN", "client", "data_connection_lost", client_id, serving,
                        session_prefix(*runtime.client), runtime.client->last_acked_seq(),
                        {{"message", acknowledged.error().message}});
          }
        }
      }

      update_load_metrics(towers);
      snapshots_.publish(make_snapshot(now, towers, clients));
      if (scenario_.simulation.realtime_factor > 0.0) {
        const double delay = static_cast<double>(scenario_.simulation.tick_ms) *
                             scenario_.simulation.realtime_factor;
        std::this_thread::sleep_for(
            std::chrono::milliseconds(static_cast<std::int64_t>(std::llround(delay))));
      }
    }

    summary.snapshots_published = snapshots_.published_count();
    summary.success = summary.fatal_errors == 0 && summary.sequence_gaps == 0 &&
                      summary.duplicate_sequences == 0 &&
                      summary.frames_sent == summary.frames_acknowledged;
    for (const TowerRuntime& runtime : towers) {
      summary.towers.push_back({.tower_id = runtime.config.id.value(),
                                .capacity = runtime.config.capacity,
                                .maximum_active_clients = runtime.maximum_active_clients});
    }
    write_event(files, simulation_time_ms_.load(), "INFO", "runner", "simulation_stopped", {}, {},
                {}, 0, {{"interrupted", summary.interrupted}, {"success", summary.success}});
    stop_components();
    const auto saved = write_summary(options_.output_directory, summary);
    if (!saved) {
      return core::Result<RunSummary>::failure(saved.error());
    }
    return core::Result<RunSummary>::success(std::move(summary));
  }

  void process_faults(const std::int64_t now, std::vector<TowerRuntime>& towers,
                      OutputFiles& files) {
    for (const model::FaultConfig& fault : scenario_.faults) {
      const auto iterator = std::ranges::find(
          towers, fault.tower_id.value(), [](const auto& item) { return item.config.id.value(); });
      if (iterator == towers.end()) {
        continue;
      }
      if (now == fault.at_ms && !iterator->faulted) {
        iterator->faulted = true;
        iterator->server->stop();
        write_event(files, now, "WARN", "fault", "tower_outage_started", {},
                    iterator->config.id.value());
      }
      if (now == fault.at_ms + fault.duration_ms && iterator->faulted) {
        iterator->faulted = false;
        const auto restarted = iterator->server->start();
        write_event(files, now, restarted ? "INFO" : "ERROR", "fault",
                    restarted ? "tower_outage_ended" : "tower_restart_failed", {},
                    iterator->config.id.value());
      }
    }
  }

  static bool tower_running(const std::vector<TowerRuntime>& towers,
                            const std::string_view tower_id) {
    const auto iterator = std::ranges::find(
        towers, tower_id, [](const auto& item) { return item.config.id.value(); });
    return iterator != towers.end() && iterator->server->running();
  }

  static std::optional<std::string> attach_best(ClientRuntime& runtime,
                                                const std::vector<controller::TowerRecord>& towers,
                                                std::vector<model::TowerCandidate> candidates,
                                                const bool recovering) {
    std::ranges::sort(candidates, [](const auto& left, const auto& right) {
      if (left.score_db == right.score_db) {
        return left.tower_id < right.tower_id;
      }
      return left.score_db > right.score_db;
    });
    for (const model::TowerCandidate& candidate : candidates) {
      if (!candidate.available || candidate.rsrp_dbm < -200.0 ||
          candidate.active_clients + candidate.reserved_slots >= candidate.capacity) {
        continue;
      }
      const controller::TowerRecord* tower = find_tower(towers, candidate.tower_id);
      if (tower == nullptr) {
        continue;
      }
      const auto attached =
          recovering ? runtime.client->recover(*tower) : runtime.client->attach(*tower);
      if (attached) {
        return candidate.tower_id;
      }
    }
    return std::nullopt;
  }

  void handle_handover(const std::int64_t now, ClientRuntime& runtime,
                       const std::vector<controller::TowerRecord>& towers,
                       const std::vector<model::TowerCandidate>& candidates, RunSummary& summary,
                       OutputFiles& files) const {
    auto decision = runtime.client->evaluate_handover(now, candidates, scenario_.radio);
    if (!decision || decision.value().kind != model::HandoverDecisionKind::request_handover ||
        !decision.value().target_tower_id.has_value()) {
      return;
    }
    const std::string source(runtime.client->serving_tower_id());
    const std::string target = *decision.value().target_tower_id;
    const auto* target_record = find_tower(towers, target);
    const auto* serving_candidate = find_candidate(candidates, source);
    const auto* target_candidate = find_candidate(candidates, target);
    if (target_record == nullptr || serving_candidate == nullptr || target_candidate == nullptr) {
      return;
    }
    ++summary.handovers_attempted;
    runtime.handover_visible_until_ms = now + scenario_.simulation.tick_ms;
    const auto started_at = std::chrono::steady_clock::now();
    auto grant = runtime.client->request_handover(*target_record, serving_candidate->score_db,
                                                  target_candidate->score_db);
    bool succeeded = false;
    std::string failure;
    if (grant) {
      const auto executed = runtime.client->execute_handover(target, grant.value(), now);
      succeeded = static_cast<bool>(executed);
      if (!executed) {
        failure = executed.error().message;
      }
    } else {
      failure = grant.error().message;
    }
    const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::steady_clock::now() - started_at)
                              .count();
    if (succeeded) {
      ++summary.handovers_succeeded;
    } else {
      ++summary.handovers_failed;
    }
    files.handovers << now << ',' << runtime.config->id.value() << ',' << source << ',' << target
                    << ',' << serving_candidate->score_db << ',' << target_candidate->score_db
                    << ',' << (succeeded ? "success" : "failed") << ',' << duration << ','
                    << failure << '\n';
    write_event(files, now, succeeded ? "INFO" : "WARN", "handover",
                succeeded ? "handover_completed" : "handover_failed", runtime.config->id.value(),
                succeeded ? target : source, session_prefix(*runtime.client),
                runtime.client->last_acked_seq(),
                {{"source", source}, {"target", target}, {"failure", failure}});
  }

  static void update_load_metrics(std::vector<TowerRuntime>& towers) {
    for (TowerRuntime& runtime : towers) {
      runtime.maximum_active_clients =
          std::max(runtime.maximum_active_clients, runtime.server->active_clients());
    }
  }

  static visualization::SimulationSnapshot make_snapshot(
      const std::int64_t now, const std::vector<TowerRuntime>& towers,
      const std::vector<ClientRuntime>& clients) {
    visualization::SimulationSnapshot snapshot{
        .simulation_time_ms = now, .towers = {}, .clients = {}};
    snapshot.towers.reserve(towers.size());
    snapshot.clients.reserve(clients.size());
    for (const TowerRuntime& runtime : towers) {
      snapshot.towers.push_back({.id = runtime.config.id.value(),
                                 .position = {.x_units = runtime.config.position.x_m,
                                              .y_units = runtime.config.position.y_m},
                                 .active_clients = runtime.server->active_clients(),
                                 .capacity = runtime.config.capacity,
                                 .available = runtime.server->running()});
    }
    for (const ClientRuntime& runtime : clients) {
      std::optional<std::string> serving;
      if (runtime.connected) {
        serving = std::string(runtime.client->serving_tower_id());
      }
      snapshot.clients.push_back(
          {.id = runtime.config->id.value(),
           .position = {.x_units = runtime.position.x_m, .y_units = runtime.position.y_m},
           .connection_state = runtime.connected
                                   ? visualization::ClientConnectionState::connected
                                   : visualization::ClientConnectionState::disconnected,
           .serving_tower_id = std::move(serving),
           .handover_in_progress = runtime.handover_visible_until_ms >= now});
    }
    return snapshot;
  }

  model::Scenario scenario_;
  RunOptions options_;
  visualization::SnapshotChannel snapshots_;
  std::atomic<std::int64_t> simulation_time_ms_{0};
  std::atomic<bool> stop_requested_{false};
  std::atomic<bool> running_{false};
  std::thread worker_;
  std::mutex result_mutex_;
  std::optional<core::Result<RunSummary>> result_;
};

SimulationRunner::SimulationRunner(model::Scenario scenario, RunOptions options)
    : implementation_(std::make_unique<Implementation>(std::move(scenario), std::move(options))) {}

SimulationRunner::~SimulationRunner() = default;

core::Result<void> SimulationRunner::start() { return implementation_->start(); }

core::Result<RunSummary> SimulationRunner::join() { return implementation_->join(); }

core::Result<RunSummary> SimulationRunner::run() {
  const auto started = start();
  if (!started) {
    return core::Result<RunSummary>::failure(started.error());
  }
  return join();
}

void SimulationRunner::request_stop() noexcept { implementation_->request_stop(); }

bool SimulationRunner::running() const noexcept { return implementation_->running(); }

visualization::SnapshotChannel& SimulationRunner::snapshots() noexcept {
  return implementation_->snapshots();
}

}  // namespace cellsim::runner
