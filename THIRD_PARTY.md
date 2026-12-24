# Third-party work

- **[Misaki](https://github.com/hexgrad/misaki)** by hexgrad, Apache-2.0 (`licenses/Apache-2.0.txt`). `src/lexicon.blood`, `src/phonemes.blood` and `src/speech.blood` are a modified port to Blood of the American English parts of `misaki/en.py` at `fba1236595f2d2bf21d414ba6e57d25256afada3`. The tokenizer, tagger and number words are new code and replace spaCy and num2words. The espeak fallback is not included.
- **[onnxruntime](https://github.com/microsoft/onnxruntime)** by Microsoft, MIT (`native/onnxruntime/LICENSE`). Its C headers are copied into `native/onnxruntime`. The library itself is installed separately.
- **[Blood](https://github.com/anomalyco/blood)** by Anomaly, MIT (`licenses/blood/LICENSE`). Built copies of blurt contain parts of its runtime and standard library, which include third-party work listed in `licenses/blood/THIRD-PARTY-NOTICES.md`.

The model files are not part of this repository. All are Apache-2.0: [Kokoro-82M](https://huggingface.co/hexgrad/Kokoro-82M) by hexgrad, [graphemes_to_phonemes_en_us](https://huggingface.co/PeterReid/graphemes_to_phonemes_en_us) by PeterReid, and Misaki's dictionaries.
