#pragma once
#include <filesystem>
#include <fstream>

inline constexpr int TestSkipped = 3;

// Existing test bodies keep their detailed logs. Check their final stream
// state before the runner publishes the result of the invocation.
class TestReport : public std::ofstream {
public:
    explicit TestReport(const std::filesystem::path& path);
    ~TestReport();
};

std::filesystem::path TestRepository();
std::filesystem::path InheritedTestRun();
bool PathInTestRun(const std::filesystem::path& path,const std::filesystem::path& run);
void WriteTestImage(const std::filesystem::path& path);
