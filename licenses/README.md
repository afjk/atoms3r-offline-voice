# Component and model notices

This repository contains the local integration source; full model files and the Koyori upstream checkout are obtained locally by tools/prepare.sh. The following notices accompany their source/derived components. Relative links in copied upstream notices refer to their original repository.

- StackChan Offline Talk (ikai): [upstream MIT](https://github.com/ochisamu/stackchan-offline-talk/blob/c91519d0edd33148662ea730d70fae8a38aa8e25/LICENSE). The `klm.c/h`, endpoint detector, ASR adapter and related upstream code retain their original license; the ASR implementation retains Apache-2.0.
- [StackChan dialogue model documentation and complete attribution](https://github.com/ochisamu/stackchan-offline-talk/blob/c91519d0edd33148662ea730d70fae8a38aa8e25/stackchan/training/SLM-LICENSE.md): CC BY-SA 4.0. The local derived Q3 weight layout uses row-wise symmetric re-quantization with adjusted scales; zlib is only the storage encoding. The BPE vocabulary is unchanged.
- [chibi-ASR attribution and changes](https://github.com/ochisamu/stackchan-offline-talk/blob/c91519d0edd33148662ea730d70fae8a38aa8e25/licenses/chibi-asr-NOTICE.md), [FLEURS notice](https://github.com/ochisamu/stackchan-offline-talk/blob/c91519d0edd33148662ea730d70fae8a38aa8e25/licenses/FLEURS.md), [six-layer ASR documentation](https://github.com/ochisamu/stackchan-offline-talk/blob/c91519d0edd33148662ea730d70fae8a38aa8e25/stackchan/asr_s3/README.md). The six-layer ASR weight conversion is unchanged; the local adapter uses the AtomS3R flash layout and one ASR thread by default.
- Koyori-TTS Nano: [licensing](https://github.com/yossy79/Koyori-TTS-Nano/blob/ae6da0502c52b38479ec8a2324d95fcfffc4cb04/LICENSING.md), [voice conditions](https://github.com/yossy79/Koyori-TTS-Nano/blob/ae6da0502c52b38479ec8a2324d95fcfffc4cb04/speakers/koyori/NOTICE.md). Unmodified Koyori acoustic model; only three code files are adapted for ESP-IDF. The upstream checkout retains the original notices and dictionary license.
- libfvad v1.0: see `firmware/components/fvad/LICENSE` and `PATENTS`.
- efont: extracted subset of 403 glyphs from M5GFX v0.3.2; see `firmware/main/efont-COPYRIGHT.txt`.
- ESP-IDF 5.5.5 and M5Unified/M5GFX/esp-dsp dependency source and respective licenses are fetched at build time.

Any downstream distribution of compiled firmware must include the relevant model, code and third-party notices and abide by their terms. This is not a blanket MIT license for third-party weights or voices.
