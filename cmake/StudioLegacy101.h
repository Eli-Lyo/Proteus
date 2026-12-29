// Frozen receipt for Studio 1.0.1 packages and installed workers.
#pragma once
namespace engineer::studioLegacy101 {
inline constexpr auto version = "1.0.1";
inline constexpr unsigned count = 58;
inline constexpr long long size = 63380420;
inline constexpr auto paths = "14ee04fc50c0fcbff0a30af0237773fe9b1736ebeaac9b88e8f6cb30ee895f99";
inline constexpr auto payload = "988d1a8bb501550070a4a0309839ec822f96f79510cfd0310f0668937b7174e4";
struct Binary { const char *name; long long size; const char *digest; };
inline constexpr Binary binaries[] = {
    {"engineer_pro_imaging.exe", 1335296, "3c793e3b7aa106a29ebe196f19fe70a928cbed15c94d7e41ae4d47be89069b33"},
    {"libraw.dll", 1450496, "37a20369b0d17d20005cc8c6a336817c15b85b120fa2aef5709d5cc57a634cde"},
    {"ffmpeg.exe", 529920, "2f3a779ad33c5d14bef18564ce7155e69910f708d35e196e8b264fa84b2c5bb0"},
    {"ffprobe.exe", 223232, "a28c185b71a089d1a90f0f71a1ecf1264891f2b7ccf99ccef8c7e4417815e3eb"},
    {"avcodec-63.dll", 53063168, "21da6b084155b6671aa0cbd63e93e3d56c66904dd441544aa53c2a8bb6458a0a"},
    {"avformat-63.dll", 1421824, "d4079e34bdff7b0aadb6313e6da9db74e0bff3bebcb2a0e1e7f5f2598c80cea4"},
    {"avfilter-12.dll", 350720, "ce974951220bf4fcd709237498538515d1ef30f67f1eb790ac296200c06a97d0"},
    {"avutil-61.dll", 1075200, "c8b1be2604d520fff03971522a47dcee4df6446b14ea32e3d7a1d10e8b4595f3"},
    {"swresample-7.dll", 184832, "c6e291da980131d95984bbd2e17d208ede264d085019c6c737a4363e8cb7ab3a"},
    {"swscale-10.dll", 2350080, "f7a16a5b082de027e25b498e4c365dc81c30293037814c7f0b5ea2e0d21db42a"},
    {"engineer_subtitle.exe", 62976, "74ac5fc44e697b7c73efad2b674cc2297cdd530661bee5289adb777fcd3d7aed"},
    {"engineer_vector.exe", 145920, "8b0999672b0a9623e9e6ed87a750e419a6f19b0fd0174afde3827a334fa587a1"},
    {"engineer_fonts.exe", 767488, "a2f0961a5442d098122bad6f395132a39c0dd6063f927bc9c684958ff9286a41"},
    {"engineer_color.exe", 99328, "274b627428bfe711d181235732a175a1d725fbce378720af83ea389a581ea60d"},
};
} // namespace engineer::studioLegacy101
