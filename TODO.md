# TODO

Steps for the first release, in build order.

- [ ] **Speak a sentence**: `blurt "Hello there"` plays the sentence in a natural voice. The model files are put in place by hand.
- [ ] **Run it on a Mac without the model**: The first run downloads the model and shows progress. Later runs work offline.
- [ ] **Pipe text in**: `pbpaste | blurt` speaks whatever arrives on stdin.
- [ ] **Hear text longer than a paragraph**: Text over the model's input limit is spoken to the end instead of failing or being cut off. Short pauses between chunks are fine.
- [ ] **Speak a file**: `blurt -f notes.txt` reads the file aloud, with a clear error if it can't be read.
