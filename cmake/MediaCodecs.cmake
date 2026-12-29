# Core and Studio share the same closed codec registry. Do not auto-enable platform codecs.
file(SHA256 "${CMAKE_CURRENT_LIST_FILE}" media_key)
set(audio_in "pcm_*,adpcm_ima_qt,adpcm_ima_wav,adpcm_ms,mp3,mp3float,flac,alac,opus,vorbis")
set(video_in "libdav1d,vp8,vp9,mjpeg,png,rawvideo,ffv1,wrapped_avframe")
set(audio_out "pcm_s16le,alac,flac,libmp3lame,libopus,libvorbis")
set(video_out "libvpx_vp9,mjpeg,png,rawvideo,wrapped_avframe")
set(readers "avi,flac,flv,matroska,mov,mp3,ogg,wav")
set(writers "avi,flac,ipod,matroska,mov,mp3,mp4,null,ogg,opus,wav,webm")
if(studio_media)
    string(APPEND audio_in ",wavpack")
    string(APPEND audio_out ",pcm_s32le,pcm_s16be,pcm_s24be,pcm_s32be,wavpack,pcm_s24le")
    string(APPEND video_in ",apng,gif,webp,webp_anim,ass,ssa,srt,subrip,webvtt,mov_text,text")
    string(APPEND video_out ",libaom_av1,apng,gif,libwebp_anim,libwebp,srt,subrip,ass,webvtt,mov_text")
    string(APPEND readers ",aiff,wv,ivf,av1,obu,apng,gif,webp_anim,srt,ass,webvtt")
    string(APPEND writers ",aiff,wv,ivf,apng,gif,webp,srt,ass,webvtt")
endif()
set(media_options
    --disable-mediafoundation
    --disable-demuxers --enable-demuxer=${readers}
    --disable-muxers --enable-muxer=${writers}
    --disable-encoders --enable-encoder=${audio_out},${video_out}
    --disable-decoders --enable-decoder=${audio_in},${video_in}
    --disable-parsers --enable-parser=av1,flac,mjpeg,mpegaudio,opus,png,vorbis,vp8,vp9,webp,gif
    --disable-bsfs --enable-bsf=av1_frame_merge,av1_frame_split,av1_metadata,vp9_superframe,vp9_superframe_split,pcm_rechunk,null)
