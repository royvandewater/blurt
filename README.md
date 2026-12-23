# blurt

A macOS command-line tool that speaks text aloud in a natural-sounding voice. It is for people who use the built-in `say` command and want better speech. A neural text-to-speech model runs locally, so speech is free, private, and works offline once the model is downloaded. It is written in [Blood](https://blood-lang.org/) and has its own interface rather than copying the flags of `say`.

## Planned for the first version

- Speak text passed as arguments
- Speak text piped through stdin
- Speak the contents of a text file
- Generate speech on the Mac with a local neural model (Kokoro is the starting choice)
- Download the model on first use, then work offline

## Try it

You need macOS, [Blood](https://blood-lang.org/) and onnxruntime:

```sh
brew install onnxruntime
```

Put the model files (about 335 MB) in `~/Library/Application Support/blurt`:

```sh
mkdir -p ~/"Library/Application Support/blurt" && cd ~/"Library/Application Support/blurt"
curl -fL -o model.onnx https://huggingface.co/richardr1126/Kokoro-82M-OpenReader/resolve/72e618ac6494b23866bdf9574a3ca6070063f51c/onnx/model.onnx
curl -fL -o af_heart.bin https://huggingface.co/onnx-community/Kokoro-82M-v1.0-ONNX/resolve/1939ad2a8e416c0acfeecc08a694d14ef25f2231/voices/af_heart.bin
curl -fL -o g2p.safetensors https://huggingface.co/PeterReid/graphemes_to_phonemes_en_us/resolve/a5631b285d18d59483c32c0c3379cb9fac924f4b/model.safetensors
curl -fL -O https://raw.githubusercontent.com/hexgrad/misaki/fba1236595f2d2bf21d414ba6e57d25256afada3/misaki/data/us_gold.json
curl -fL -O https://raw.githubusercontent.com/hexgrad/misaki/fba1236595f2d2bf21d414ba6e57d25256afada3/misaki/data/us_silver.json
```

Other Kokoro exports, including onnx-community's `model.onnx`, do not load in Homebrew's onnxruntime 1.32.

Then, from this repository:

```sh
blood build blurt.main -o ./blurt
./blurt "Hello there"
pbpaste | ./blurt
./blurt -f notes.txt
```

`blood test` runs the tests. Some of them need the model files.
