#pragma once

#include <iostream>
#include <vector>
#include <string>
#include <functional>
#include <cmath>
#include <chrono>
#include <sstream>

namespace maxxdsp::test {

struct TestFailure {
    std::string file;
    int line;
    std::string message;
};

class TestCase {
public:
    std::string suiteName;
    std::string testName;
    std::function<void()> testFunc;
    std::vector<TestFailure> failures;
    bool fatalFailed = false;

    TestCase(std::string suite, std::string test, std::function<void()> func)
        : suiteName(std::move(suite)), testName(std::move(test)), testFunc(std::move(func)) {}
};

class TestRegistry {
public:
    static TestRegistry& instance() {
        static TestRegistry reg;
        return reg;
    }

    void registerTest(const std::string& suite, const std::string& name, std::function<void()> func) {
        tests.emplace_back(suite, name, std::move(func));
    }

    TestCase* currentTest = nullptr;

    int runAll() {
        int passed = 0;
        int failed = 0;
        std::cout << "[==========] Running " << tests.size() << " tests.\n";
        auto startTotal = std::chrono::high_resolution_clock::now();

        for (auto& t : tests) {
            currentTest = &t;
            std::cout << "[ RUN      ] " << t.suiteName << "." << t.testName << "\n";
            auto start = std::chrono::high_resolution_clock::now();

            try {
                t.testFunc();
            } catch (const std::exception& e) {
                t.failures.push_back({__FILE__, __LINE__, std::string("Unhandled exception: ") + e.what()});
            } catch (...) {
                t.failures.push_back({__FILE__, __LINE__, "Unhandled non-std exception occurred"});
            }

            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::high_resolution_clock::now() - start).count();

            if (t.failures.empty() && !t.fatalFailed) {
                std::cout << "[       OK ] " << t.suiteName << "." << t.testName << " (" << elapsed << " ms)\n";
                passed++;
            } else {
                std::cout << "[  FAILED  ] " << t.suiteName << "." << t.testName << " (" << elapsed << " ms)\n";
                for (const auto& f : t.failures) {
                    std::cout << f.file << ":" << f.line << ": Failure: " << f.message << "\n";
                }
                failed++;
            }
        }

        auto totalElapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::high_resolution_clock::now() - startTotal).count();

        std::cout << "[==========] " << tests.size() << " tests ran (" << totalElapsed << " ms total).\n";
        std::cout << "[  PASSED  ] " << passed << " tests.\n";
        if (failed > 0) {
            std::cout << "[  FAILED  ] " << failed << " tests.\n";
            return 1;
        }
        return 0;
    }

private:
    std::vector<TestCase> tests;
};

struct TestRegistrar {
    TestRegistrar(const std::string& suite, const std::string& name, std::function<void()> func) {
        TestRegistry::instance().registerTest(suite, name, std::move(func));
    }
};

inline void recordFailure(const std::string& file, int line, const std::string& msg, bool fatal = false) {
    if (TestRegistry::instance().currentTest) {
        TestRegistry::instance().currentTest->failures.push_back({file, line, msg});
        if (fatal) {
            TestRegistry::instance().currentTest->fatalFailed = true;
        }
    }
}

} // namespace maxxdsp::test

#define TEST(suite, name) \
    void suite##_##name##_Test(); \
    static ::maxxdsp::test::TestRegistrar suite##_##name##_Registrar(#suite, #name, suite##_##name##_Test); \
    void suite##_##name##_Test()

#define EXPECT_TRUE(cond) \
    do { \
        if (!(cond)) { \
            ::maxxdsp::test::recordFailure(__FILE__, __LINE__, "Expected true: " #cond); \
        } \
    } while (0)

#define EXPECT_FALSE(cond) \
    do { \
        if (cond) { \
            ::maxxdsp::test::recordFailure(__FILE__, __LINE__, "Expected false: " #cond); \
        } \
    } while (0)

#define EXPECT_EQ(val1, val2) \
    do { \
        if (!((val1) == (val2))) { \
            std::ostringstream ss; \
            ss << "Expected equality of (" #val1 ") and (" #val2 ") -> (" << (val1) << ") vs (" << (val2) << ")"; \
            ::maxxdsp::test::recordFailure(__FILE__, __LINE__, ss.str()); \
        } \
    } while (0)

#define EXPECT_NE(val1, val2) \
    do { \
        if ((val1) == (val2)) { \
            std::ostringstream ss; \
            ss << "Expected inequality of (" #val1 ") and (" #val2 ") -> both equal " << (val1); \
            ::maxxdsp::test::recordFailure(__FILE__, __LINE__, ss.str()); \
        } \
    } while (0)

#define EXPECT_NEAR(val1, val2, abs_error) \
    do { \
        double diff = std::abs(static_cast<double>(val1) - static_cast<double>(val2)); \
        if (diff > static_cast<double>(abs_error)) { \
            std::ostringstream ss; \
            ss << "Expected near (" #val1 ") and (" #val2 ") with tolerance " #abs_error \
               << " -> (" << (val1) << ") vs (" << (val2) << "), diff=" << diff; \
            ::maxxdsp::test::recordFailure(__FILE__, __LINE__, ss.str()); \
        } \
    } while (0)

#define ASSERT_TRUE(cond) \
    do { \
        if (!(cond)) { \
            ::maxxdsp::test::recordFailure(__FILE__, __LINE__, "Assertion failed (fatal): " #cond, true); \
            return; \
        } \
    } while (0)
