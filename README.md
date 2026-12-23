# blurt

A macOS command-line tool that speaks text aloud in a natural-sounding voice. It is for people who use the built-in `say` command and want better speech. A neural text-to-speech model runs locally, so speech is free, private, and works offline once the model is downloaded. It is written in [Blood](https://blood-lang.org/) and has its own interface rather than copying the flags of `say`.

## Planned for the first version

- Speak text passed as arguments
- Speak text piped through stdin
- Speak the contents of a text file
- Generate speech on the Mac with a local neural model (Kokoro is the starting choice)
- Download the model on first use, then work offline
