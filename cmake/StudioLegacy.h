// Frozen receipt for already installed Studio 1.0.0 workers.
#pragma once
namespace engineer::studioLegacy {
inline constexpr auto version = "1.0.0";
inline constexpr unsigned count = 58;
inline constexpr long long size = 63375812;
inline constexpr auto paths = "14ee04fc50c0fcbff0a30af0237773fe9b1736ebeaac9b88e8f6cb30ee895f99";
inline constexpr auto payload = "2c162f53be1f8385491280e938c585ed022e56d34215e2df70e4ac3e8889f232";
struct Binary { const char *name; long long size; const char *digest; };
inline constexpr Binary binaries[] = {
    {"engineer_pro_imaging.exe", 1333760, "1784fcb4353c569a1cd28fc7292ab30849df939a5b794dc8f1dc00b25b9cdb39"},
    {"libraw.dll", 1450496, "37a20369b0d17d20005cc8c6a336817c15b85b120fa2aef5709d5cc57a634cde"},
    {"ffmpeg.exe", 529920, "2f3a779ad33c5d14bef18564ce7155e69910f708d35e196e8b264fa84b2c5bb0"},
    {"ffprobe.exe", 223232, "a28c185b71a089d1a90f0f71a1ecf1264891f2b7ccf99ccef8c7e4417815e3eb"},
    {"avcodec-63.dll", 53063168, "21da6b084155b6671aa0cbd63e93e3d56c66904dd441544aa53c2a8bb6458a0a"},
    {"avformat-63.dll", 1421824, "d4079e34bdff7b0aadb6313e6da9db74e0bff3bebcb2a0e1e7f5f2598c80cea4"},
    {"avfilter-12.dll", 350720, "ce974951220bf4fcd709237498538515d1ef30f67f1eb790ac296200c06a97d0"},
    {"avutil-61.dll", 1075200, "c8b1be2604d520fff03971522a47dcee4df6446b14ea32e3d7a1d10e8b4595f3"},
    {"swresample-7.dll", 184832, "c6e291da980131d95984bbd2e17d208ede264d085019c6c737a4363e8cb7ab3a"},
    {"swscale-10.dll", 2350080, "f7a16a5b082de027e25b498e4c365dc81c30293037814c7f0b5ea2e0d21db42a"},
    {"engineer_subtitle.exe", 62976, "494beebec7331ef9da94974ca12492310f0934cc13e916671e5024212de7cd5d"},
    {"engineer_vector.exe", 143872, "3c2fdd83b4588c3394fd66a34f421e479057c6c44bf7e0ccb28bc8ae0c3de22e"},
    {"engineer_fonts.exe", 767488, "9e524b908e53185289f8034d601442698334c13abcd7e6fa6cb8df21bf837e2e"},
    {"engineer_color.exe", 98304, "269a9b056c0d939f44bb0e58eec20bf71aee62a2ba904795e2a96e7c89258943"},
};
} // namespace engineer::studioLegacy
