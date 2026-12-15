# Video decode heat cap (boot 46, 2026-12-13)

No hardware video decoder: YouTube decodes on the CPU (c2.android.* software codecs); 96 C with YouTube.
`media_codecs.xml` in /vendor/etc enables AOSP's own "slow-cpu" variant of the swcodec APEX list
(Codec2InfoBuilder isVariantExpressionEnabled, <Settings><Variant>): VP9 max 1280x720 (block-count 3600),
AVC/HEVC max 2048x2048 at 491520 blocks/s, no AV1 software decoder.
Tested live (bind mount of a /vendor/etc copy, mediaserver restart): dumpsys media.player shows the new
limits. YouTube played (avc + vp9), peak 84 C instead of 96 C. Not on the card yet.
