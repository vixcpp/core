#include <vix/config/Config.hpp>

#include <memory>
#include <type_traits>
#include <utility>

#if !defined(VIX_CORE_WITH_MYSQL) || VIX_CORE_WITH_MYSQL != 1
#error This consumer checks the enabled MySQL declaration contract.
#endif

static_assert(std::is_same_v<decltype(std::declval<vix::config::Config &>().getDbConnection()),
    std::shared_ptr<vix::config::sql::Connection>>);

int main() { return 0; }
