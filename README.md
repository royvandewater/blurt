# blurt

A command-line tool for macOS and Linux that speaks text aloud in a natural-sounding voice. It is for people who use the built-in `say` command and want better speech. A neural text-to-speech model runs locally, so speech is free, private, and works offline once the model is downloaded. It is written in [Blood](https://blood-lang.org/) and has its own interface rather than copying the flags of `say`.

## Features

- Speaks text passed as arguments, piped through stdin, or read from a file
- Generates speech on your computer with a local neural model, [Kokoro](https://huggingface.co/hexgrad/Kokoro-82M)
- Downloads the model on first use, then works offline
- Reads out file names, web addresses, code, dates, times, units and fractions
- Offers 20 American voices, and loads custom ones
- Changes the pitch and speed
- Adds human-sounding slips, such as "um" and restarted sentences
- Saves speech to a WAV file, or to an M4A file on macOS
- Speaks from other Blood programs, as a [library](#use-it-as-a-library)

## Install

Every [release](https://github.com/royvandewater/blurt/releases) has a build for Macs with Apple silicon (macOS 15 or later). It needs nothing else installed:

```sh
curl -fsSL https://github.com/royvandewater/blurt/releases/latest/download/blurt-macos-arm64.tar.gz | tar -xz
./blurt-macos-arm64/blurt "Hello there"
```

The build is not signed with an Apple developer certificate, so macOS blocks it if it is downloaded with a browser. Downloading it with `curl`, as above, avoids that.

### Linux

There are also builds for arm64 and amd64 Linux, `blurt-linux-arm64.tar.gz` and `blurt-linux-amd64.tar.gz`. They play speech through [PipeWire](https://pipewire.org/), the sound system of most current desktop distributions (version 0.3.48 or later). Without it, they can still save WAV files, with `blurt -o hello.wav "Hello there"`. They can't save M4A files, because that needs a program that only macOS has.

They need glibc 2.34 or later (such as Ubuntu 22.04 or Debian 12) and `/usr/bin/curl`. The amd64 build also needs a processor with AVX2.

## Build it

You need macOS or Linux, and [Blood](https://blood-lang.org/). From this repository:

```sh
blood build blurt.main -o ./blurt
./blurt "Hello there"
echo "Hello there" | ./blurt
./blurt -f notes.txt
./blurt -v bella "Hello there"
./blurt --pitch +5 "Hello there"
./blurt --speed 1.5 "Hello there"
./blurt --humanize 0.25 "I was thinking maybe we should go and try it"
./blurt -o hello.m4a "Hello there"
./blurt --voices
./blurt --version
./blurt --help
```

`-v NAME` or `--voice NAME` chooses one of Kokoro's 20 American voices, and `--voices` lists them. The default is `heart`. Each other voice is downloaded (about 0.5 MB) the first time it is used.

To add a voice, save a Kokoro voice file as `~/Library/Application Support/blurt/voices/NAME.bin`, with a name Kokoro's own voices don't use. `blurt -v NAME` then speaks with it and `--voices` lists it. The file must hold 510 × 256 little-endian 32-bit floats (522,240 bytes) and nothing else. [inno-kokoro](https://github.com/remsky/inno-kokoro) makes such a voice from a short recording; its `.npy` output has a header that must be removed first.

Text that isn't ordinary writing is read out the way a person would say it:

| Written | Spoken |
| --- | --- |
| `./app-data.md` | dot slash app data dot M D |
| `https://github.com/royvandewater` | github dot com slash royvandewater |
| `--output-file` | dash dash output file |
| `v1.2.0` | V one dot two dot zero |
| `x != 5` | X not equals five |
| `2026-12-24`, `Dec 12th` | December twenty fourth, twenty twenty six; December twelfth |
| `3:05 PM` | three oh five P M |
| `5-10` | five to ten |
| `5km`, `90°`, `100MB` | five kilometers, ninety degrees, one hundred megabytes |
| `1/2`, `8/10` | one half, eight out of ten |

`--pitch N` raises or lowers the voice by N semitones. `--speed N` speaks N times as fast. Both take decimals, and options go before the text. The speed must be above 0, and a pitch too extreme to play (roughly below -186 or above 82) is an error.

`--humanize N` adds about N slips per word, from 0 (the default) to 10, so 0.25 is about one slip every 4 words: fillers such as "um", repeated words, words mistaken for a similar one and then corrected ("by the lake, no, the river"), sentences that are restarted ("We should, well, we should go"), and pauses to think of about 0.4 to 1.2 seconds. They are more likely at the start of a sentence and before longer or less common words, and they differ on every run. Fillers and pauses come only where a speaker would hesitate: at the start of a sentence, clause or phrase, or just before the main word of a phrase ("the, um, restaurant"), and each filler only where it fits. They never split words that belong together, such as "New York" or "each other". Slips are never added inside amounts such as "$3 million", or next to words such as "record" whose sound depends on their neighbors.

Pitch is changed by generating slower or faster speech and playing it back at the opposite rate, so the pace stays about the same but not exactly. The pace drifts more and the voice sounds less natural when `--pitch` and `--speed` together ask the model for less than half or more than double its normal speed, such as `--pitch -12 --speed 2`. Very low speeds and very high pitches also take much more time and memory, because the model generates more audio. They are an error if one part of the text would take more than about 8 minutes to generate as normal-rate audio.

`-o FILE` or `--output-file FILE` saves the speech to a file instead of playing it. The name must end in `.wav` or `.m4a`, and a file already there is replaced. WAV takes about 2.9 MB per minute; M4A is much smaller and is made with macOS's `afconvert`, so it can't be saved on Linux.

Speech goes straight to the sound output as one continuous stream. It starts as soon as the first part of the text is ready, and later parts are generated while earlier ones play.

Ctrl-C, or `kill`, stops the speech at once and removes blurt's temporary files. With `-o`, the file is written only after all the speech is ready, so stopping blurt before then leaves any file already there as it was. `kill -9` can't be caught: it leaves a small `.blurt` folder in the system's temporary folder.

The first run downloads the voice model (about 335 MB) to `~/Library/Application Support/blurt` and shows progress. If it is interrupted, the next run continues where it stopped. After that, blurt works offline. The download addresses and checksums are in `src/models.blood` and `src/voices.blood`.

blurt runs the model with its own Blood code, and uses `model.onnx` only for the model's weights. It looks them up by the names they have in this file, so other exports of Kokoro don't work.

`blood test --release` runs the tests. Without `--release` the model runs so slowly that its tests time out. The ones for blurt's own logic use a fake model that returns made-up audio at once, and a few run the real model. Some need the model files, and one downloads the `michael` voice if it is missing.

GitHub Actions lints, builds, generates speech for a sentence, runs the example program and runs the tests on every push. It runs on amd64 and arm64 Linux, so it does not check M4A conversion or playback on macOS. On Linux, `.github/playback-test` plays speech to a virtual PipeWire device and compares what arrives there with the saved file. The macOS build is made on Linux too, with [Zig](https://ziglang.org/) as the C compiler and linker, and is not run there. The Blood and Zig versions it installs are named in `.github/workflows/ci.yml`.

## Use it as a library

Other [Blood](https://blood-lang.org/) programs can speak with blurt too. Add it to one with:

```sh
blood pkg add github:royvandewater/blurt@v1.9.4 --allow-ffi --caps=.Env,.Fs,.Process,.Random,.Scheduler,.Stdio
```

`blurt.say` plays the speech and returns when it ends. `blurt.synthesize` returns the speech as audio samples instead:

```blood
namespace greeter

pub fn main() -> u8 {
    provide { std.sys.Host, std.tasks.PoolTasks, blurt.kokoro.Native } {
        try {
            blurt.say("Hello there", blurt.Options { voice: "bella", speed: 1.2 })?
            let speech = blurt.synthesize("Hello there", blurt.Options {})?
            std.sys.Stdio.eprintln("${speech.samples.len()} samples at ${speech.sample_rate} per second")
            0
        } catch {
            blurt.Failed { message } => {
                std.sys.Stdio.eprintln(message)
                1
            },
        }
    }
}
```

Every field of `blurt.Options` can be left out:

| Field | Default | Meaning |
| --- | --- | --- |
| `voice: str` | `"heart"` | a name from `blurt --voices` |
| `pitch: f64` | `0.0` | semitones above the normal voice, or below it if negative |
| `speed: f64` | `1.0` | how many times as fast to speak, above 0 |
| `humanize: f64` | `0.0` | about how many slips to add per word, from 0 to 10 |
| `show_progress: bool` | `false` | print the progress of downloads to stderr |

`blurt.synthesize` returns a `blurt.Speech`, whose `samples: Vec<f32>` are mono, mostly between -1 and 1, and meant to be played at `sample_rate: u32` samples per second. The rate is 24000 unless `pitch` changes it. There are no samples if the text has nothing to speak. Both functions fail with `blurt.Failed`, whose `message: str` says what went wrong.

The program shares its model files with the `blurt` command: the first call downloads any that are missing. On Linux, `blurt.say` needs PipeWire. Build and test the program in release mode (`blood build`, `blood run --release`, `blood test --release`), because speech takes minutes to generate without it.

Neither `blurt.say` nor `blurt.synthesize` can be called inside a `fork` or `all`, because both read environment variables, which Blood doesn't allow there. To speak while doing other work, make a `blurt.Speaker` first. It reads the environment variables once, and its `say` and `synthesize` work like the functions above but can be called from any task:

```blood
let speaker = blurt.Speaker.new()?
let (_, speech) = all {
    speaker.say("Hello there", blurt.Options {})?,
    speaker.synthesize("How are you?", blurt.Options { voice: "bella" })?
}
```

`blurt.Speaker.new` fails with `blurt.Failed` if `HOME` is not set. Calls to `say` that run at the same time play over each other.

The first speech loads the model, and it stays loaded so that later speech starts sooner. That takes about 0.45 GB of memory, or up to about 0.9 GB while it generates long text. Dropping a `blurt.Speaker` does not free it.

`blurt.unload()` frees it, which leaves the program with about 0.1 GB, or 0.2 GB after long text. It is meant for programs that run for a long time and rarely speak. The next speech loads the model again, which takes a fraction of a second. It can be called from any task, even while others are speaking: they carry on, and the memory is freed when they stop using it. Long text is spoken in several parts, and a part that starts after `blurt.unload` loads the model again, so call it once the speech has ended.

**Only `blurt.say`, `blurt.synthesize`, `blurt.unload`, `blurt.Speaker` (its `new`, `say` and `synthesize`), `blurt.Options`, `blurt.Speech`, `blurt.Failed` and `blurt.kokoro.Native` (to `provide`, as above) are supported.** Everything else that is `pub` can change in any release. [`examples/greeter`](examples/greeter) is a small program that uses them, built and run by CI.

## Releases

Every push to main that passes is published as a release, tagged with the `version` in `package.blood`. Every push to main must raise that version above the latest release, or CI fails and nothing is published. `VERSION` in `src/main.blood`, which `blurt --version` prints, must be raised to match, or the tests fail. Versions follow [semver](https://semver.org/): raise the patch number for a fix, the minor number for a new feature, and the major number for a breaking change.

## License

[MIT](LICENSE). Parts of blurt are ported from Misaki (Apache-2.0), Kokoro (Apache-2.0) and StyleTTS 2 (MIT). See [THIRD_PARTY.md](THIRD_PARTY.md).
