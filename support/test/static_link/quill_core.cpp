// 用于验证「Quill 静态库能否被不同版本链接器链接」的最小 TU
#include <quill/Backend.h>
#include <quill/Frontend.h>
#include <quill/LogMacros.h>
#include <quill/sinks/FileSink.h>

extern "C" int quill_test_add(int a, int b)
{
    return a + b;
}

extern "C" void quill_test_log(int n)
{
    quill::Backend::start();

    auto sink = quill::Frontend::create_or_get_sink<quill::FileSink>(
        "link_test.log", []() {
            quill::FileSinkConfig cfg;
            cfg.set_open_mode('w');
            return cfg;
        }());

    auto logger = quill::Frontend::create_or_get_logger("root", sink);
    LOG_INFO(logger, "link test {}", n);
    quill::Backend::stop();
}
