#include <gtest/gtest.h>

#include <climits>

// The native build compiles like the firmware (build/compile_commands.json; the Xtensa toolchain), so code the native
// tests approve also behaves the same on the Screen. CLAUDE.md: no try/catch, no std::stoi.

TEST(NativeBuild, ExceptionsAreOff)
{
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS)
    FAIL() << "exceptions are on; the firmware builds with -fno-exceptions";
#endif
}

TEST(NativeBuild, RttiIsOff)
{
#if defined(__GXX_RTTI) || defined(__cpp_rtti)
    FAIL() << "RTTI is on; the firmware builds with -fno-rtti";
#endif
}

TEST(NativeBuild, CharIsUnsigned)
{
    EXPECT_EQ(CHAR_MIN, 0) << "char is signed; xtensa-esp32s3-elf-g++ defines __CHAR_UNSIGNED__";
}
