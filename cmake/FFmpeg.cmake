# The SDK, deployments and preflight check share this exact DLL list.
set(ffmpeg_dlls
    avcodec-63.dll avdevice-63.dll avfilter-12.dll avformat-63.dll avutil-61.dll
    swresample-7.dll swscale-10.dll)
set(ffmpeg_bins ffmpeg.exe ffprobe.exe ${ffmpeg_dlls})
set(ffmpeg_notices LICENSE LICENSE.md README.txt)
set(ffmpeg_sdk_name "ffmpeg-9.1-shared")
