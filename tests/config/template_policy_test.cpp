#include <vix/app/App.hpp>
#include <vix/http/ResponseWrapper.hpp>
#include <vix/view/TemplateView.hpp>

#include <iostream>
#include <stdexcept>
#include <string_view>

int main()
{
  // Keep the actual frontend entry points linked without starting a server
  // or constructing its worker runtime.
  auto volatile configure = &vix::App::templates;
  auto volatile render = &vix::http::ResponseWrapper::render;
  if (configure == nullptr || render == nullptr)
    return 1;
  try
  {
    vix::view::TemplateView unavailable{nullptr};
    return 2;
  }
#ifdef VIX_CORE_NO_TEMPLATE
  catch (const std::runtime_error &error)
  {
    if (std::string_view{error.what()}.find("disabled") == std::string_view::npos)
      return 3;
    std::cout << "Core template policy: disabled\n";
  }
#else
  catch (const std::invalid_argument &error)
  {
    if (std::string_view{error.what()}.find("valid template engine") == std::string_view::npos)
      return 3;
    std::cout << "Core template policy: enabled\n";
  }
#endif
  return 0;
}
