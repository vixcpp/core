# Vix.cpp Core Module

Native application foundation for Vix.cpp.

The Core module provides the main runtime layer used to build HTTP applications in C++ with routes, handlers, middleware, requests, responses, configuration, TLS, static files, templates, runtime execution, async I/O integration, and server lifecycle management.

## Documentation

Full documentation is available here:

https://docs.vixcpp.com/modules/core/

API reference:

https://docs.vixcpp.com/modules/core/api-reference

Engineering article about the official Core benchmark baseline:

https://blog.vixcpp.com/posts/vix-core/vix-core-benchmark-baseline-v263

## What Core provides

- `vix::App`
- HTTP server
- Routing system
- Request and response objects
- Middleware
- Route groups
- Static files
- Templates
- Configuration
- TLS support
- Runtime executor integration
- Async I/O integration
- Server lifecycle management
- Performance benchmarks for core runtime paths

## Public header

```cpp
#include <vix.hpp>
```

You can also include Core directly:

```cpp
#include <vix/core.hpp>
```

## Minimal HTTP server

```cpp
#include <vix.hpp>

int main()
{
  vix::App app;

  app.get("/", [](vix::Request &req, vix::Response &res)
  {
    (void)req;

    res.text("Hello from Vix");
  });

  app.run(8080);

  return 0;
}
```

Run:

```bash
vix run main.cpp
```

Open:

```text
http://localhost:8080
```

## JSON API example

```cpp
#include <vix.hpp>

int main()
{
  vix::App app;

  app.get("/api/status", [](vix::Request &req, vix::Response &res)
  {
    (void)req;

    res.json({
      {"status", "ok"},
      {"server", "Vix.cpp"}
    });
  });

  app.run(8080);

  return 0;
}
```

## Route groups

```cpp
#include <vix.hpp>

int main()
{
  vix::App app;

  app.group("/api", [](auto api)
  {
    api.get("/status", [](vix::Request &req, vix::Response &res)
    {
      (void)req;

      res.json({
        {"status", "ok"},
        {"scope", "api"}
      });
    });

    api.get("/users/{id}", [](vix::Request &req, vix::Response &res)
    {
      res.json({
        {"id", req.param("id")},
        {"name", "Vix user"}
      });
    });
  });

  app.run(8080);

  return 0;
}
```

## Core architecture

```text
App
  -> Router
  -> HTTPServer
  -> Session
  -> Transport
  -> RuntimeExecutor
  -> Runtime
  -> Async I/O
```

Core connects the public application API with the runtime, async I/O, HTTP server, routing layer, request parser, response system, middleware pipeline, and server lifecycle.

Core is an application and SDK component, rather than a prerequisite of Vix
Engine, Seed or Diagnostics. Its native build, feature policies and tests are
declared in `vix.toml`. From the containing Vix workspace, build with
`vix build core::core --backend native` and select regressions with
`vix test core:: --backend native`. External CMake consumers retain the
generated `vix::core` compatibility target.

## Performance benchmarks

Core includes an official benchmark suite used to track performance across releases and detect regressions before changes are merged or released.

The benchmark suite covers:

```text
runtime.task
runtime.queue
runtime.scheduler
runtime.worker

executor.submit
executor.post
executor.metrics

router.match
router.registration

http.request
http.response

session.fake_transport

app.route_registration
app.group_registration
```

The official v2.6.3 benchmark baseline was generated in Release mode on Linux x86_64 with GCC 13.3.0.

Read the full engineering note here:

https://blog.vixcpp.com/posts/vix-core/vix-core-benchmark-baseline-v263

### Build benchmarks

Official benchmark numbers must be generated from a Release build.

The native Vix workspace exposes each benchmark as an explicit, nondefault
target. Use its current CLI or the explicitly built development Seed. From the
integration workspace, replacing `vix-seed` with that binary's path:

```bash
vix-seed . --target core::runtime-task-bench --profile release --jobs 2
vix-seed . --target core::router-match-bench --profile release --jobs 2
```

Build the declared targets you intend to measure. Vix reports the actual artifact
paths in its native context. Set `vix_benchmark_backend` to the containing backend
directory for that Release context before using the examples below. The `bench`
feature controls Core's separate `VIX_BENCH_MODE` route and is not required to
build these benchmark programs. The full baseline runner requires all fourteen
benchmark executables listed above in the same explicitly selected directory.

### Run one benchmark

```bash
"$vix_benchmark_backend/core_router_match_bench"
```

Write JSON output:

```bash
"$vix_benchmark_backend/core_router_match_bench" \
  benchmarks/results/dev/core_router_match_bench.json
```

### Run the full benchmark suite

```bash
./scripts/run_core_benchmarks.sh \
  --bin-dir "$vix_benchmark_backend" \
  --out-dir benchmarks/results/dev \
  --version dev \
  --runner local \
  --machine local
```

### Create an official baseline

```bash
./scripts/run_core_benchmarks.sh \
  --bin-dir "$vix_benchmark_backend" \
  --out-dir benchmarks/baselines/v2.6.3 \
  --version v2.6.3 \
  --runner official \
  --machine vix-bench-runner-1
```

### Compare against a baseline

```bash
./scripts/compare_core_benchmarks.py \
  benchmarks/baselines/v2.6.3 \
  benchmarks/results/current
```

By default, the comparison uses:

```text
median_ops_per_sec
```

Higher is better.

The default thresholds are:

```text
WARN = -5%
FAIL = -10%
```

Use custom thresholds:

```bash
./scripts/compare_core_benchmarks.py \
  benchmarks/baselines/v2.6.3 \
  benchmarks/results/current \
  --warn 5 \
  --fail 10
```

## Benchmark rules

Use native Debug builds for development, debugging, and compile validation.

Use `release` builds for performance measurements.

```text
dev / debug = compile, test, debug
release     = measure performance
```

Official baselines should not be generated from debug builds.

For stable results:

- use the same machine when possible,
- avoid heavy background tasks,
- keep the runner name stable,
- keep the machine name stable,
- store baselines under versioned directories,
- compare future changes against the official baseline.

## Build

The native integration workspace declares Core's sources, dependencies, features
and tests in `vix.toml`. Use the current CLI or Seed built by its prepared source
bootstrap. Core's explicit targets do not require internal CMake or Ninja.

```bash
vix build core::core --backend native -d /absolute/path/to/vix
vix build core::core --backend native -d /absolute/path/to/vix -r
```

Vix reports artifact paths for the selected native profile and toolchain. Warm
builds reuse verified objects and libraries through Engine's ordinary caches.
External source-package CMake configuration and the `vix::core` alias are generated
from the same native model with explicit foundation/provider boundaries.

## Tests

The native test command builds the selected test targets and executes their
registered policies:

```bash
vix test core:: --backend native -d /absolute/path/to/vix --fail-fast
```

Benchmarks are separately selected Release targets. Their commands and the
explicit benchmark artifact directory are described above.

## Useful links

- Core documentation: https://docs.vixcpp.com/modules/core/
- Core API reference: https://docs.vixcpp.com/modules/core/api-reference
- Core benchmark baseline article: https://blog.vixcpp.com/posts/vix-core/vix-core-benchmark-baseline-v263
- Build command: https://docs.vixcpp.com/cli/build
- Tests command: https://docs.vixcpp.com/cli/tests
- Documentation: https://docs.vixcpp.com/
- Engineering notes: https://blog.vixcpp.com/
- Registry: https://registry.vixcpp.com/
- GitHub: https://github.com/vixcpp/vix

## License

MIT License.

See [`LICENSE`](../../LICENSE) for details.
