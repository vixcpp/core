#include <vix/http/Response.hpp>
#include <vix/http/ResponseWrapper.hpp>
#include <vix/ui/html/HtmlResponse.hpp>
#include <stdexcept>

int main()
{
  vix::http::Response response;
  vix::http::ResponseWrapper wrapper(response);
  wrapper.ui(vix::ui::HtmlResponse::html("<p>native provider</p>", 201));
  if (response.status() != 201 || response.body() != "<p>native provider</p>" ||
      response.header("Content-Type") != "text/html; charset=utf-8" ||
      response.header("X-Content-Type-Options") != "nosniff")
    throw std::runtime_error("Core did not consume the actual external UI response");
  wrapper.ui(vix::ui::HtmlResponse::html("must be suppressed", 204));
  if (response.status() != 204 || !response.body().empty())
    throw std::runtime_error("Core UI integration did not retain no-content response semantics");
}
