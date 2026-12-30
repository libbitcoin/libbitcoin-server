/**
 * Copyright (c) 2011-2026 libbitcoin developers
 *
 * This file is part of libbitcoin.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#ifndef LIBBITCOIN_BS_EXECUTOR_HPP
#define LIBBITCOIN_BS_EXECUTOR_HPP

#include <atomic>
#include <format>
#include <future>
#include <optional>
#include <thread>
#include <unordered_map>
#include <bitcoin/server.hpp>

namespace libbitcoin {
namespace server {

// This class is just an ad-hoc user interface wrapper on the node.
class executor
{
private:
    // Singleton, private constructor.
    executor(parser& metadata, std::istream&, std::ostream& output,
        std::ostream& error);

public:
    DELETE_COPY_MOVE(executor);

    // Get the singleton instance.
    static executor& factory(parser& metadata, std::istream& input,
        std::ostream& output, std::ostream& error);

    // Called from main.
    bool dispatch();

    // Called from main, blocks until stopped if started by service control
    // manager, otherwise returns false (noop on posix).
    static bool service(parser& metadata, std::istream& input,
        std::ostream& error);

    // Release shutdown monitor.
    ~executor();

private:
    // Executor.
    void handle_started(const system::code& ec);
    void handle_subscribed(const system::code& ec,
        network::net::object_key key);
    void handle_running(const system::code& ec);
    bool handle_stopped(const system::code& ec);

    // Store dumps.
    void dump_version(bool stored) const;
    void dump_schema();
    void dump_hardware(bool initialized) const;
    void dump_options() const;
    void dump_configuration() const;
    void dump_body_sizes() const;
    void dump_records() const;
    void dump_buckets() const;
    void dump_progress() const;
    void dump_load_factors() const;

    // Warnings.
    void warn_hardware(system::string_list& out, bool initialized) const;
    void warn_memory(system::string_list& out) const;
    void warn_space(system::string_list& out) const;
    void warn_storage(system::string_list& out) const;
    void warn_wallet(system::string_list& out) const;
    bool prompt_warnings() const;

    // Store functions.
    bool check_store_path(bool create=false) const;
    bool create_store(bool details = false);
    bool initialize_store(bool details=false);
    bool open_store(bool details=false);
    code open_store_coded(bool details=false);
    bool close_store(bool details=false);
    bool reload_store(bool details=false);
    bool restore_store(bool details=false);
    bool hot_backup_store(bool details=false);
    bool cold_backup_store(bool details=false);
    code migrate_store(bool& migrated, bool details=false);
    code reconfigure_store(bool& reconfigured, bool details=false);
    bool is_reconfigurable() const;
    bool prompt_milestone_store() const;
    bool prompt_migrate_store() const;
    bool prompt_reconfigure_store(uint32_t added, uint32_t removed) const;
    void apply_envelope();

    // Long-running queries (scans).
    void scan_flags() const;
    void scan_buckets() const;
    template <typename Table>
    void scan_buckets(const std::string& name, const Table& table,
        size_t records) const;
    void scan_collisions();
    template <typename Table>
    void scan_collisions(const std::string& name, size_t records,
        size_t buckets, size_t k, system::string_list& distributions,
        system::string_list& filters, const auto& get_key) const;

    // Command line (defaults to do_run).
    bool do_help();
    bool do_version();
    bool do_hardware();
    bool do_settings();
    bool do_make();
    bool do_backup();
    bool do_restore();
    bool do_transform();
    bool do_daemon();
    bool do_flags();
    bool do_information();
    bool do_buckets();
    bool do_collisions();
#if defined(HAVE_SELF_TESTS)
    bool do_get(const system::hash_digest& hash);
    bool do_put(const system::hash_digest& hash);
#endif

    // Runtime options.
    void do_hot_backup();
    void do_close();
    void do_suspend();
    void do_resume();
    void do_report_work();
    void do_reload_store();
    void do_menu() const;
#if defined(HAVE_SELF_TESTS)
    void do_test() const;
#endif
    void do_info() const;
    void do_report_condition() const;
    void subscribe_capture();

#if defined(HAVE_SELF_TESTS)
    // Self tests.
    void read_test(const system::hash_digest& hash) const;
    void write_test(const system::hash_digest& hash);
#endif

    // Logging.
    using log_sink = std::optional<database::file::stream::out::rotator>;
    using event_sink = std::optional<system::ofstream>;
    using interest_ptr = network::logger::interest::ptr;
    log_sink create_log_sink() const;
    event_sink create_event_sink() const;
    interest_ptr create_log_interest() const;
    void subscribe_log(std::ostream* sink);
    void subscribe_events(std::ostream& sink);
    void logger(const std::string& message) const;
    void log_stopping();

    // Runner.
    void stopper(const std::string& message);
    void subscribe_connect();
    void subscribe_close();
    bool do_run();
    
    // Other user-facing values.
    static const std::string name_;
    static const std::string close_;

    // Runtime options.
    static const std::unordered_map<std::string, uint8_t> options_;
    static const std::unordered_map<uint8_t, std::string> options_menu_;

    // Runtime toggles.
    static const std::unordered_map<std::string, uint8_t> toggles_;
    static const std::unordered_map<uint8_t, std::string> toggles_menu_;
    static const std::unordered_map<uint8_t, bool> defined_;

    // Runtime events.
    static const std::unordered_map<uint8_t, std::string> fired_;

    parser& metadata_;
    server_node::ptr node_{};
    server_node::store store_;
    server_node::query query_;
    node::count_t sequence_{};
    std::atomic_bool result_{ true };

    std::istream& input_;
    std::ostream& output_;
    network::logger log_;
    network::capture capture_{ input_, close_ };
    const interest_ptr log_interest_;
    interest_ptr event_interest_{};

    // Shutdown.
    // ------------------------------------------------------------------------

    static constexpr int unsignalled{ -1 };
    static constexpr int signal_none{ -2 };

    static std::atomic<int> signal_;
    static std::promise<bool> stopped_;
    static std::promise<bool> stopping_;
    static std::optional<std::thread> poller_thread_;

    // Service notifications, noops unless running as a service.
    static bool service_;
    static std::atomic_bool exited_;
    static std::atomic_bool starting_;
    static void notify_starting();
    static void notify_running();
    static void notify_stopping();

    // Service installation, platform-specific.
    static uint32_t delete_service() NOEXCEPT;
    static uint32_t create_service(const std::filesystem::path& config,
        const std::filesystem::path& logs, const std::string& account,
        const std::string& password) NOEXCEPT;

    static bool interactive();
    static void initialize_stop();
    static void uninitialize_stop();
    static void poll_for_stopping();
    static void wait_for_stopping();
    static void set_signal_handlers();
    static void create_hidden_window();
    static void destroy_hidden_window();
    static void stop(int signal=signal_none);
    static void handle_stop(int code);
    static bool canceled();

#if defined(HAVE_WINDOWS)
    static HWND window_handle_;
    static std::promise<bool> window_ready_;
    static std::optional<std::thread> window_thread_;
    static BOOL WINAPI control_handler(DWORD signal);
    static LRESULT CALLBACK window_proc(HWND handle, UINT message,
        WPARAM wparam, LPARAM lparam);

    static SERVICE_STATUS_HANDLE status_handle_;
    static std::atomic<DWORD> state_;
    static std::atomic_bool failed_;
    static std::istream* service_input_;
    static std::ostream* service_error_;
    static parser* service_metadata_;
    static void report_status(DWORD state) NOEXCEPT;
    static DWORD grant_logon_right(const std::string& account) NOEXCEPT;
    static void WINAPI service_main(DWORD argc, LPWSTR* argv) NOEXCEPT;
    static DWORD WINAPI service_handler(DWORD control, DWORD type,
        LPVOID data, LPVOID context) NOEXCEPT;
#endif

    static std::string command_line(
        const std::filesystem::path& config) NOEXCEPT;
};

} // namespace server
} // namespace libbitcoin

#endif
