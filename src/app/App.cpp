/**
 *
 *  @file App.cpp
 *  @author Gaspard Kirira
 *
 *  Copyright 2025, Gaspard Kirira.  All rights reserved.
 *  https://github.com/vixcpp/vix
 *  Use of this source code is governed by a MIT license
 *  that can be found in the License file.
 *
 *  Vix.cpp
 *
 */
#include <vix/app/App.hpp>
#include <vix/executor/RuntimeExecutor.hpp>
#include <vix/http/RequestHandler.hpp>
#include <vix/router/Router.hpp>
#include <vix/server/HTTPServer.hpp>
#ifndef VIX_CORE_NO_TEMPLATE
#include <vix/template/Engine.hpp>
#include <vix/template/FileSystemLoader.hpp>
#endif
#include <vix/view/TemplateView.hpp>
#include <vix/Version.hpp>

#include <vix/openapi/register_docs.hpp>
#include <vix/router/Router.hpp>
#include <vix/env/GetBool.hpp>
#include <vix/env/GetOr.hpp>
#include <vix/env/Has.hpp>
#include <vix/log/Logger.hpp>

#include <atomic>
#include <cctype>
#include <csignal>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <chrono>
#include <utility>

namespace
{
  static std::atomic<std::uint64_t> g_rid_seq{0};
  static std::once_flag g_module_init_once;

  inline vix::log::Logger &core_logger()
  {
    return vix::log::Logger::getInstance();
  }

  std::string core_env_or(std::string_view key, std::string_view fallback)
  {
    std::string value = vix::env::get_or(key, fallback);

#if defined(_WIN32)
    // The Vix2 lookup contract treated an empty Windows variable as absent.
    if (value.empty())
      return std::string(fallback);
#endif

    return value;
  }

  bool core_env_bool(std::string_view key, bool fallback)
  {
    if (!vix::env::has(key))
      return fallback;

    const auto parsed = vix::env::get_bool(key);
    if (parsed)
      return parsed.value();

#if defined(_WIN32)
    // Preserve the Vix2 distinction: an empty Windows variable was absent,
    // while a non-empty invalid value evaluated to false.
    if (vix::env::get_or(key).empty())
      return fallback;
#endif

    return false;
  }

  static void install_access_logs(vix::App &app)
  {
    app.use(
        [](vix::http::Request &req,
           vix::http::ResponseWrapper &res,
           vix::App::Next next)
        {
          static const bool kAccessLogs = core_env_bool("VIX_ACCESS_LOGS", true);
          if (!kAccessLogs)
          {
            next();
            return;
          }

          if (!core_logger().enabled(vix::log::Logger::Level::Debug))
          {
            next();
            return;
          }

          using clock = std::chrono::steady_clock;
          const auto t0 = clock::now();
          const auto rid = g_rid_seq.fetch_add(1, std::memory_order_relaxed) + 1;

          next();

          const auto t1 = clock::now();
          const auto ms =
              std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
          const int status = vix::http::is_valid_status(res.res.status())
                                 ? res.res.status()
                                 : vix::http::OK;

          core_logger().logf(
              vix::log::Logger::Level::Debug,
              "request_done",
              "rid", static_cast<unsigned long long>(rid),
              "method", req.method(),
              "path", req.path(),
              "status", status,
              "duration_ms", static_cast<long long>(ms));
        });
  }

  void join_or_detach_thread(std::thread &t, const char *name)
  {
    if (!t.joinable())
    {
      return;
    }

    if (t.get_id() == std::this_thread::get_id())
    {
      try
      {
        core_logger().log(
            vix::log::Logger::Level::Warn,
            "{}: detaching current thread during shutdown",
            name);
        t.detach();
      }
      catch (...)
      {
      }

      return;
    }

    try
    {
      t.join();
    }
    catch (const std::exception &e)
    {
      core_logger().log(
          vix::log::Logger::Level::Warn,
          "{}: join failed during shutdown: {}",
          name,
          e.what());

      try
      {
        if (t.joinable())
        {
          t.detach();
        }
      }
      catch (...)
      {
      }
    }
  }

  vix::log::Logger::Level parse_log_level_from_env()
  {
    using Level = vix::log::Logger::Level;

    const std::string raw = core_env_or("VIX_LOG_LEVEL", "warn");
    std::string s;
    s.reserve(raw.size());

    for (char c : raw)
    {
      s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    if (s == "trace")
      return Level::Trace;
    if (s == "debug")
      return Level::Debug;
    if (s == "info")
      return Level::Info;
    if (s == "warn" || s == "warning")
      return Level::Warn;
    if (s == "error")
      return Level::Error;
    if (s == "critical")
      return Level::Critical;

    return Level::Warn;
  }

  std::size_t compute_executor_threads()
  {
    auto hc = std::thread::hardware_concurrency();
    if (hc == 0)
      hc = 4;

    return static_cast<std::size_t>(hc);
  }

  std::shared_ptr<vix::executor::RuntimeExecutor> make_default_executor()
  {
    const auto threads = static_cast<std::uint32_t>(compute_executor_threads());

    auto exec = std::make_shared<vix::executor::RuntimeExecutor>(threads);
    exec->start();
    return exec;
  }

  void register_bench_route(vix::router::Router &router)
  {
    auto handler = [](vix::http::Request &req, vix::http::ResponseWrapper &res)
    {
      (void)req;

#ifdef VIX_BENCH_MODE
      res.ok().text("OK");
#else
      res.ok().text("OK");
#endif
    };

    using HandlerT = vix::http::RequestHandler<decltype(handler)>;
    auto h = std::make_shared<HandlerT>("/bench", handler);
    router.add_route("GET", "/bench", h);
  }

  static std::atomic<bool> g_signal_stop_requested{false};

  static void handle_stop_signal(int /*signum*/)
  {
    g_signal_stop_requested.store(true, std::memory_order_relaxed);
  }

  bool request_accepts_html(const vix::http::Request &req)
  {
    const std::string accept = req.header("Accept");

    if (accept.empty())
      return true;

    return accept.find("text/html") != std::string::npos ||
           accept.find("*/*") != std::string::npos;
  }
} // namespace

namespace vix
{
  using Logger = vix::log::Logger;

  static vix::App::ModuleInitFn &module_init_ref()
  {
    static vix::App::ModuleInitFn fn = nullptr;
    return fn;
  }

  void App::set_module_init(ModuleInitFn fn)
  {
    module_init_ref() = fn;
  }

  static void init_modules_once()
  {
    std::call_once(g_module_init_once, []
                   {
                     if (auto fn = module_init_ref())
                     {
                       fn();
                     } });
  }

  App::App()
      : config_(),
        router_(nullptr),
        executor_(make_default_executor()),
        server_(std::make_unique<vix::server::HTTPServer>(config_, executor_))
  {
    core_logger().setLevelFromEnv("VIX_LOG_LEVEL");
    core_logger().setFormatFromEnv("VIX_LOG_FORMAT");

    if (core_env_bool("VIX_LOG_ASYNC", true))
      core_logger().setAsync(true);
    else
      core_logger().setAsync(false);

    Logger::Context ctx;
    ctx.module = "App";
    core_logger().setContext(ctx);

    try
    {
      init_modules_once();

      router_ = server_->getRouter();
      if (!router_)
      {
        core_logger().throwError("Failed to get Router from HTTPServer");
      }

      setup_not_found_handler_();

      if (core_env_bool("VIX_DOCS", true))
      {
        vix::openapi::register_openapi_and_docs(*router_, "Vix API", "2.8.4");
      }

      install_access_logs(*this);
      register_bench_route(*router_);
    }
    catch (const std::exception &e)
    {
      core_logger().throwError("Failed to initialize App: {}", e.what());
    }
  }

  App::App(std::shared_ptr<vix::executor::RuntimeExecutor> executor)
      : config_(),
        router_(nullptr),
        executor_(std::move(executor)),
        server_(std::make_unique<vix::server::HTTPServer>(config_, executor_))
  {
    if (!executor_)
    {
      core_logger().throwError("App: executor cannot be null");
    }

    executor_->start();

    core_logger().setPattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
    core_logger().setLevel(parse_log_level_from_env());

    if (core_env_bool("VIX_LOG_ASYNC", true))
      core_logger().setAsync(true);
    else
      core_logger().setAsync(false);

    if (core_env_bool("VIX_INTERNAL_LOGS", false))
    {
      core_logger().setPattern("[%Y-%m-%d %H:%M:%S.%e] [%^%l%$] %v");
      core_logger().setLevel(parse_log_level_from_env());
    }
    else
    {
      core_logger().setLevel(Logger::Level::Critical);
    }

    Logger::Context ctx;
    ctx.module = "App";
    core_logger().setContext(ctx);

    try
    {
      init_modules_once();

      router_ = server_->getRouter();
      if (!router_)
      {
        core_logger().throwError("Failed to get Router from HTTPServer");
      }

      setup_not_found_handler_();

      if (core_env_bool("VIX_DOCS", true))
      {
        vix::openapi::register_openapi_and_docs(*router_, "Vix API", "0.0.0");
      }

      install_access_logs(*this);
      register_bench_route(*router_);
    }
    catch (const std::exception &e)
    {
      core_logger().throwError("Failed to initialize App: {}", e.what());
    }
  }

  void App::setup_not_found_handler_()
  {
    router_->setNotFoundHandler(
        [this](const vix::http::Request &req,
               vix::http::Response &res) -> vix::async::core::task<void>
        {
          vix::http::ResponseWrapper resw(res, template_view_.get());

          // Static fallback
          if (this->try_static_file_(const_cast<vix::http::Request &>(req), resw))
          {
            co_return;
          }

          // Default 404
          res.set_status(vix::http::NOT_FOUND);

          nlohmann::json j{
              {"error", "Route not found"},
              {"hint", "Check path, method, or API version"},
              {"method", req.method()},
              {"path", req.target()}};

          vix::http::Response::json_response(res, j, vix::http::NOT_FOUND);
          res.set_header("Connection", "close");
          res.set_should_close(true);

          co_return;
        });
  }

  App &App::templates(const std::string &directory)
  {
#ifdef VIX_CORE_NO_TEMPLATE
    (void)directory;
    throw std::runtime_error("Template support is disabled in this build");
#else
    auto loader =
        std::make_shared<vix::template_::FileSystemLoader>(directory);

    template_engine_ =
        std::make_shared<vix::template_::Engine>(std::move(loader));

    template_view_ =
        std::make_unique<vix::view::TemplateView>(template_engine_);

    templates_directory_ = directory;

    return *this;
#endif
  }

  bool App::has_views() const noexcept
  {
    return static_cast<bool>(template_engine_) &&
           static_cast<bool>(template_view_);
  }

  vix::view::TemplateView &App::views()
  {
    if (!template_view_)
    {
      throw std::runtime_error(
          "App::views() called before templates() configuration");
    }

    return *template_view_;
  }

  const vix::view::TemplateView &App::views() const
  {
    if (!template_view_)
    {
      throw std::runtime_error(
          "App::views() called before templates() configuration");
    }

    return *template_view_;
  }

  App::~App()
  {
    if (listen_called_.load(std::memory_order_relaxed) &&
        !wait_called_.load(std::memory_order_relaxed))
    {
      core_logger().log(Logger::Level::Warn, "listen() without wait()");
    }

    close();
  }

  vix::server::HTTPServer &App::server() noexcept
  {
    return *server_;
  }

  vix::executor::RuntimeExecutor &App::executor() noexcept
  {
    return *executor_;
  }

  void App::request_stop_from_signal() noexcept
  {
    stop_requested_.store(true, std::memory_order_release);
    stop_cv_.notify_all();
  }

  void App::listen_port(int port, ListenPortCallback cb)
  {
    listen(port, [this, cb = std::move(cb)]()
           {
             const int bound = server_->bound_port();
             if (cb)
             {
               cb(bound);
             } });
  }

  void App::listen(const vix::config::Config &cfg, ListenCallback on_listen)
  {
    config_ = cfg;
    listen(config_.getServerPort(), std::move(on_listen));
  }

  void App::listen(ListenCallback on_listen)
  {
    listen(config_.getServerPort(), std::move(on_listen));
  }

  void App::listen(int port, ListenCallback on_listen)
  {
    using clock = std::chrono::steady_clock;

    if (closed_.load(std::memory_order_acquire))
    {
      core_logger().log(
          Logger::Level::Warn,
          "App::listen() called after close(); create a new App instance instead");
      return;
    }

    listen_called_.store(true, std::memory_order_relaxed);

    if (started_.exchange(true, std::memory_order_relaxed))
    {
      core_logger().log(Logger::Level::Warn, "App::listen() called but server is already running");
      return;
    }

    const auto t0 = clock::now();

    stop_requested_.store(false, std::memory_order_relaxed);
    config_.setServerPort(port);

#ifdef SIGPIPE
    std::signal(SIGPIPE, SIG_IGN);
#endif

    std::signal(SIGINT, handle_stop_signal);

#ifdef SIGTERM
    std::signal(SIGTERM, handle_stop_signal);
#endif

    server_thread_ = std::thread(
        [this]()
        {
          try
          {
            server_->run();
          }
          catch (const std::exception &e)
          {
            server_->report_startup_failure(e.what());
            try
            {
              core_logger().log(
                  Logger::Level::Error,
                  "App server thread stopped with exception: {}",
                  e.what());
            }
            catch (...)
            {
            }

            stop_requested_.store(true, std::memory_order_release);
            stop_cv_.notify_all();
          }
          catch (...)
          {
            server_->report_startup_failure("unknown server startup error");
            try
            {
              core_logger().log(
                  Logger::Level::Error,
                  "App server thread stopped with unknown exception");
            }
            catch (...)
            {
            }

            stop_requested_.store(true, std::memory_order_release);
            stop_cv_.notify_all();
          }
        });
    if (server_->wait_for_startup() != vix::server::HTTPServer::StartupState::Ready)
    {
      const std::string startup_error = server_->startup_error();
      close();
      throw std::runtime_error("Server startup failed on port " + std::to_string(port) + ": " + startup_error);
    }
    const int bound = server_->bound_port();

    const auto t1 = clock::now();
    int ready_ms = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());

    if (ready_ms < 1)
    {
      ready_ms = 1;
    }

    vix::server::ServerReadyInfo info;
    info.app = "vix.cpp";
    info.version = std::string(vix::VERSION);
    info.ready_ms = ready_ms;
    info.mode = dev_mode_ ? "dev" : "run";

    if (!vix::env::get_or("VIX_MODE").empty())
    {
      info.mode = vix::server::StartupPresentation::mode_from_env();
    }

    info.scheme = config_.isTlsEnabled() ? "https" : "http";
    info.host = "localhost";
    info.port = (bound != 0) ? bound : config_.getServerPort();
    info.base_path = "/";
    info.show_ws = false;

    const auto th = compute_executor_threads();
    info.threads = th;
    info.max_threads = th;

    {
      std::lock_guard<std::mutex> lock(ready_info_mutex_);
      last_ready_info_ = info;
      has_ready_info_.store(true, std::memory_order_relaxed);
    }

    if (on_listen)
    {
      on_listen();
    }
    else
    {
      vix::server::StartupPresentation::emit_server_ready(info);
    }
  }

  void App::wait()
  {
    wait_called_.store(true, std::memory_order_relaxed);

    bool should_close = false;
    std::unique_lock<std::mutex> lock(stop_mutex_);

    for (;;)
    {
      if (closed_.load(std::memory_order_acquire))
      {
        break;
      }

      if (g_signal_stop_requested.exchange(false, std::memory_order_acq_rel))
      {
        stop_requested_.store(true, std::memory_order_release);
        stop_cv_.notify_all();
        should_close = true;
        break;
      }

      if (stop_requested_.load(std::memory_order_acquire))
      {
        should_close = true;
        break;
      }

      stop_cv_.wait_for(
          lock,
          std::chrono::milliseconds(10),
          [this]()
          {
            return closed_.load(std::memory_order_acquire) ||
                   stop_requested_.load(std::memory_order_acquire) ||
                   g_signal_stop_requested.load(std::memory_order_acquire);
          });
    }

    lock.unlock();

    if (should_close)
    {
      close();
    }
  }

  void App::close()
  {
    stop_requested_.store(true, std::memory_order_release);
    stop_cv_.notify_all();

    const bool had_server_thread = server_thread_.joinable();

    const bool was_started =
        started_.exchange(false, std::memory_order_acq_rel) ||
        had_server_thread;

    bool expected = false;
    const bool first_close = closed_.compare_exchange_strong(
        expected,
        true,
        std::memory_order_acq_rel,
        std::memory_order_acquire);

    if (!first_close)
    {
      join_or_detach_thread(server_thread_, "App::server_thread");
      return;
    }

    if (!was_started)
    {
      return;
    }

    if (shutdown_cb_)
    {
      try
      {
        shutdown_cb_();
      }
      catch (...)
      {
      }
    }

    try
    {
      server_->stop_async();
      server_->stop_blocking();
    }
    catch (const std::exception &e)
    {
      try
      {
        core_logger().log(
            Logger::Level::Warn,
            "App::close: server shutdown failed: {}",
            e.what());
      }
      catch (...)
      {
      }
    }
    catch (...)
    {
      try
      {
        core_logger().log(
            Logger::Level::Warn,
            "App::close: server shutdown failed with unknown exception");
      }
      catch (...)
      {
      }
    }

    join_or_detach_thread(server_thread_, "App::server_thread");
  }

  void App::run()
  {
    listen();
    wait();
    close();
  }

  void App::run(int port)
  {
    listen(port);
    wait();
    close();
  }

  void App::run(const vix::config::Config &cfg)
  {
    listen(cfg);
    wait();
    close();
  }

  void App::use(Middleware mw)
  {
    middlewares_.push_back(MiddlewareEntry{"", std::move(mw)});
  }

  void App::use(std::string prefix, Middleware mw)
  {
    middlewares_.push_back(
        MiddlewareEntry{normalize_prefix(std::move(prefix)), std::move(mw)});
  }

  void App::protect_exact(std::string path, Middleware mw)
  {
    std::string match = normalize_prefix(std::move(path));
    use(match, [mw = std::move(mw), match](vix::http::Request &req,
                                           vix::http::ResponseWrapper &res,
                                           Next next) mutable
        {
          if (req.path() == match)
            mw(req, res, std::move(next));
          else
            next(); });
  }

  bool App::match_middleware_prefix_(const std::string &prefix,
                                     const std::string &path) const
  {
    if (prefix.empty() || prefix == "/")
    {
      return true;
    }

    if (path.size() < prefix.size())
    {
      return false;
    }

    if (path.compare(0, prefix.size(), prefix) != 0)
    {
      return false;
    }

    if (path.size() == prefix.size())
    {
      return true;
    }

    return path[prefix.size()] == '/';
  }

  std::vector<App::Middleware> App::collect_middlewares_for_(const std::string &path) const
  {
    std::vector<Middleware> out;
    out.reserve(middlewares_.size());

    for (const auto &e : middlewares_)
    {
      if (e.prefix.empty())
      {
        out.push_back(e.mw);
      }
    }

    for (const auto &e : middlewares_)
    {
      if (!e.prefix.empty() && match_middleware_prefix_(e.prefix, path))
      {
        out.push_back(e.mw);
      }
    }

    return out;
  }

  void App::run_middleware_chain_(
      const std::vector<Middleware> &chain,
      std::size_t i,
      vix::http::Request &req,
      vix::http::ResponseWrapper &res,
      std::function<void()> final_handler)
  {
    if (i >= chain.size())
    {
      final_handler();
      return;
    }

    auto next = [&]()
    {
      run_middleware_chain_(chain, i + 1, req, res, std::move(final_handler));
    };

    chain[i](req, res, std::move(next));
  }

  void App::add_route_erased_(
      const std::string &method,
      const std::string &path,
      RouteHandler handler,
      vix::router::RouteOptions opt)
  {
    if (!router_)
      logger().throwError("Router is not initialized in App");

    auto chain = collect_middlewares_for_(path);
    RouteHandler wrapped = [chain = std::move(chain), handler = std::move(handler)](
                               vix::http::Request &req,
                               vix::http::ResponseWrapper &res) mutable
    {
      std::function<void()> final_handler = [&]()
      {
        handler(req, res);
      };
      run_middleware_chain_(chain, 0, req, res, std::move(final_handler));
    };

    using Adapter = vix::http::RequestHandler<RouteHandler>;
    auto requestHandler = std::make_shared<Adapter>(
        path,
        std::move(wrapped),
        template_view_.get());
    router_->add_route(method, path, requestHandler, opt);

    if (method != "OPTIONS")
      ensure_options_route_for_path_(path);
  }

  void App::ensure_options_route_for_path_(const std::string &path)
  {
    if (!router_ || router_->has_route("OPTIONS", path))
      return;

    auto chain = collect_middlewares_for_(path);
    RouteHandler wrapped = [chain = std::move(chain)](
                               vix::http::Request &req,
                               vix::http::ResponseWrapper &res) mutable
    {
      std::function<void()> final_handler = [&]()
      {
        if (res.res.status() == 0 && res.res.body().empty())
          res.status(204).send();
        else if (res.res.status() == 0)
          res.send();
      };
      run_middleware_chain_(chain, 0, req, res, std::move(final_handler));
    };

    using Adapter = vix::http::RequestHandler<RouteHandler>;
    auto requestHandler = std::make_shared<Adapter>(
        path,
        std::move(wrapped),
        template_view_.get());
    router_->add_route("OPTIONS", path, requestHandler, vix::router::RouteOptions{});
  }

  static App::StaticHandler &static_handler_ref()
  {
    static App::StaticHandler h{};
    return h;
  }

  static App::StaticResponseHook &static_response_hook_ref()
  {
    static App::StaticResponseHook h{};
    return h;
  }

  void App::set_static_response_hook(StaticResponseHook fn)
  {
    static_response_hook_ref() = std::move(fn);
  }

  static void maybe_run_static_response_hook(
      const vix::http::Request &req,
      vix::http::ResponseWrapper &res)
  {
    auto &hook = static_response_hook_ref();

    if (hook)
    {
      hook(req, res);
    }
  }

  void App::set_static_handler(StaticHandler fn)
  {
    static_handler_ref() = std::move(fn);
  }

  void App::static_dir(std::filesystem::path root,
                       std::string mount,
                       std::string index_file,
                       bool add_cache_control,
                       std::string cache_control,
                       bool fallthrough,
                       bool spa_fallback)
  {
    std::string normalizedMount = normalize_prefix(std::move(mount));

    if (auto &handler = static_handler_ref())
    {
      if (handler(
              *this,
              root,
              normalizedMount,
              index_file,
              add_cache_control,
              cache_control,
              fallthrough))
      {
        return;
      }
    }

    static_mounts_.push_back(StaticMount{
        std::move(root),
        std::move(normalizedMount),
        std::move(index_file),
        add_cache_control,
        std::move(cache_control),
        fallthrough,
        spa_fallback});
  }

  bool App::serve_static_from_mount_(const StaticMount &m,
                                     vix::http::Request &req,
                                     vix::http::ResponseWrapper &res)
  {
    const auto &method = req.method();
    if (!(method == "GET" || method == "HEAD"))
      return false;

    const std::string path = req.path();
    if (!match_middleware_prefix_(m.mount, path))
      return false;

    std::string rel;

    if (m.mount == "/")
    {
      rel = path;
    }
    else
    {
      rel = path.substr(m.mount.size());
    }

    if (!rel.empty() && rel.front() == '/')
      rel.erase(rel.begin());

    if (rel.empty())
      rel = m.index_file;

    if (rel.find("..") != std::string::npos)
    {
      res.status(400).text("Bad path");
      return true;
    }

    std::filesystem::path full = m.root / rel;

    std::error_code ec;
    if (std::filesystem::is_directory(full, ec))
      full /= m.index_file;

    if (!std::filesystem::exists(full, ec) || !std::filesystem::is_regular_file(full, ec))
    {
      if (m.spa_fallback && request_accepts_html(req))
      {
        const std::filesystem::path fallback = m.root / m.index_file;

        if (std::filesystem::exists(fallback, ec) &&
            std::filesystem::is_regular_file(fallback, ec))
        {
          if (m.add_cache_control)
            res.header("Cache-Control", m.cache_control);

          if (method == "HEAD")
          {
            res.file(fallback);
            res.res.set_body("");
            return true;
          }

          res.file(fallback);
          maybe_run_static_response_hook(req, res);
          return true;
        }
      }

      if (m.fallthrough)
        return false;

      res.status(404).text("Not Found");
      return true;
    }

    if (m.add_cache_control)
      res.header("Cache-Control", m.cache_control);

    if (method == "HEAD")
    {
      res.file(full);
      res.res.set_body("");
      return true;
    }

    res.file(full);
    maybe_run_static_response_hook(req, res);
    return true;
  }

  bool App::try_static_file_(vix::http::Request &req, vix::http::ResponseWrapper &res)
  {
    for (const auto &m : static_mounts_)
    {
      if (serve_static_from_mount_(m, req, res))
        return true;
    }

    return false;
  }

} // namespace vix
