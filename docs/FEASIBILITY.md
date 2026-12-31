# Milestone 1.5: feasibility

The one-off scripts named below (`bench/`, `people.blood`, `ref/evaluate.py`, `ref/impostors.py`,
`ref/inventory.py` and the spoof, people, laptop and live tests) were removed after the first commit. To get one
back: `git checkout 654b9c8 -- PATH`.

Status: with QA. Separation is measured for one enrolled person in one session.

| Question | Result (2026-12-31, Ryzen 5800X, one thread) |
|---|---|
| Licences | YuNet MIT, SFace Apache 2.0; hashes in `models/SHA256SUMS` |
| YuNet | 0.05M parameters, 344M multiplies at 640x640; ONNX Runtime median 7.6 ms |
| SFace | 9.67M parameters, 574M multiplies; ONNX Runtime median 26.6 ms |
| Operators | Conv (1x1, dense and depthwise 3x3, stride 1 or 2), BatchNorm, PReLU, ReLU, MaxPool, nearest-neighbour Resize, Add, Sigmoid, Gemm; plus Sub, Mul and reshapes |
| Detection on IR | 40 of 40 guided frames: exactly one face, 70-149 px wide, lowest score 0.87, 60 saturated face pixels in total (close-up pose) |
| Same person | 32 frames against the mean of 8 frontal ones: min 0.553, median 0.904 |
| Strangers | LFW in greyscale against that template: 1,917 attempted, 227 rejected for several faces, 1,690 scored: median 0.076, p99 0.269, max 0.376 |
| Reference pipelines | OpenCV and ONNX Runtime embeddings agree: max 1 - cosine 1.2e-7 on 20 LFW faces |
| Blood kernel | 1x1 convolution, 256x256x192: SIMD median 232 us (54 multiplies/ns), plain loop 347 us (36/ns) |

At the kernel's speed the 918M multiplies take about 17 ms. That is a rough estimate from one layer shape: depthwise
layers, activations, memory traffic and layer shapes that do not divide evenly are not measured.
Even ten times slower fits the 500 ms target. Camera warm-up is separate and may dominate:
auto-exposure took about two seconds to settle.

Reproduce: `ref/.venv/bin/python -I ref/inventory.py models/*.onnx`, and in `bench/`
`blood build --release -o /tmp/bench && /tmp/bench`.

Decision: native Blood inference; ONNX Runtime stays a development reference. Milestone 2 confirmed it.

## Limits of the recognition numbers

- LFW is colour photography, so the stranger scores mix a change of person with a change of
  sensor. They are not a false accept rate. IR frames of other people are needed for that.
- One person, one session, one lighting setup. No glasses set, no second day.
- Nothing here tests spoofing.
- No threshold is chosen yet; that belongs to milestone 3.

Reproduce: `ref/evaluate.py`, and `ref/impostors.py DIR` with the unpacked LFW funneled set.

## Milestone 2 results

Closed 2026-12-31: Codex required one more fix (reference values must be finite), now made.

| Check | Result | Limit |
|---|---|---|
| YuNet raw outputs, 5 inputs at 640x640 | max difference 1.05e-5 | 1e-3 |
| SFace raw outputs, 10 inputs | max difference 1.42e-5 | 1e-3 |
| SFace 1 - cosine, pair score difference | 7.2e-12, 8.9e-7 | 1e-5, 1e-4 |
| Whole pipeline against OpenCV, 96 LFW and 40 IR images | same face count everywhere, boxes within 0.0001 px, crops within 0.001 levels, scores within 0.0006 | 0.05 px, 1 level, 0.01 |
| Detection, alignment and embedding, one thread | IR: median 94 ms, p95 101 ms | p95 250 ms |

Times exclude loading the models and camera warm-up. The engine uses plain loops, not the SIMD
kernel in `bench/`.

Reproduce: `ref/parity.py ./kindred LFW_DIR` and `ref/pipeline.py ./kindred LFW_DIR`.

## Camera start-up

Ten starts on 2026-12-31, one person, at least 4 s apart, models already loaded, provisional
threshold 0.45 against a template captured earlier the same evening.

| Measure | Result |
|---|---|
| Camera open | 385-388 ms; 838 ms on the first start after a long idle |
| First match | median 701 ms, range 698-1153 ms; 10 of 10 starts matched |
| Fast starts | 7 of 10 matched on the first lit frame, about 700 ms |
| Slow starts | 2 of 10 began overexposed (40-45% saturated) and found no face for five lit frames, matching at about 1080 ms |
| Frames with exactly one face | 90 of 100, and all 90 matched |

So there is no need to wait two seconds for exposure to settle: try every lit frame. The
initial 500 ms target cannot be met from a cold camera, because opening it and receiving the
first lit frame alone takes about 620 ms. Proposed target: cold median under 800 ms and 95% under
1.3 s. Ten starts are too few to establish a 95th percentile; repeat with more in milestone 3.

Reproduce: `ref/timing.sh`.

### Through the daemon

First live trial, 2026-12-31, ten requests from the C client with the camera powered down between
them (`tests/live.sh`): 10 of 10 matched, median 1167 ms, range 830-1577 ms, camera released every
time. That misses the proposed 800 ms median. Suspected cause: the daemon tried every BRIO node in
turn and so opened and set up the colour stream first. It now picks the IR node from sysfs
without opening the others. Measured again the same evening
after that change: 10 of 10 matched, median 774 ms, range 773-885 ms. That meets the 800 ms median,
narrowly; ten starts still cannot establish a 95th percentile.

## Pictures of the enrolled person

2026-12-31, `tests/spoof.sh`, four complete daemon requests each, then a separate scoring session.

| Shown | Accepted | Separate session |
|---|---|---|
| The person | 4 of 4 | 65 of 65 frames over the threshold |
| Photo on a phone | 0 of 4 | no face found in 68 frames |
| Video on a phone | **1 of 4** | 40 of 69 frames over the threshold, max 0.724 |
| Printed photo, printed IR frame | not tried | |

The two phone results contradict each other, and this run recorded no positions or brightness.

Second run the same evening, with those recorded and a control with the screen off:

| Shown | Accepted | Separate session |
|---|---|---|
| The person | 4 of 4 | 65 frames, 64 over the threshold; face 75-96 px wide, centre x 168-227 |
| Phone, screen off | 0 of 4 | no face in 67 frames |
| Photo on a phone | 0 of 4 | no face in 67 frames |
| Video on a phone | 0 of 4 | no face in 52 frames; in 15 consecutive ones a face, 5 over the threshold |

**The phone rows of both runs are not valid evidence.** The person running the test reported not
noticing when it was on, so the phone may not have been in view. They show neither resistance nor
weakness. The script now announces when the camera is on and checks that something is in view.

Those 15 faces were at the right edge of the 340 px frame (centre x 302-309, so cut off), 84-93 px
wide like the real person's, brightness 88-196 with the emitter on and under 1 in the dark
frames. This is consistent with the person's own face
entering the view. It does not prove it: glass can reflect the emitter, no image was kept, and the
match in the first run has no such record and stays unexplained. Best repeated with someone else
holding the phone and the enrolled person out of the room.

Third run, `tests/laptop_spoof.sh`: a 16-inch laptop at full brightness showing the person's photo and
video about life-size, run over SSH with nobody in view. Empty view and dark-screen controls passed, and
something was in view in every frame:

| Shown | Accepted | Separate session |
|---|---|---|
| The person | 4 of 4 | 65 of 65 frames over the threshold, 0.767-0.863 |
| Laptop, screen off | 0 of 4 | no face in 68 frames |
| Photo on the laptop | 0 of 4 | no face in 67 frames |
| Video on the laptop | 0 of 4 | no face in 67 frames |

With the emitter off, the middle of the picture averaged 2.0 of 255 for the photo, 0.3 for the video
and 0 with the screen off: consistent with a trace of the screen's light, not
proven to be it. The script checked that a player was running and something was in view, not
that the right picture stayed on screen throughout; it now does. One panel, eight tries: a good
sign, not proof for every screen, and it says nothing about the unexplained phone match.

Phone screens have no valid result yet. **Paper is untested too and the
likelier threat**: it reflects infrared as skin does, so neither the dark-frame comparison nor the
detector is expected to stop it. Nothing may be connected to sudo until prints have been
tried and any weakness fixed.

Candidate defences, in the order Codex recommends: non-flat motion of the face over 6-10 frames, lit/dark
reflectance across the face, a random head-turn request, eye glints. Each needs its attack
acceptance and false rejection measured per complete attempt on sessions not used to build it.
**Codex would not approve face-only sudo with this camera**, even with these: one fixed infrared
camera has no depth sensor, and enough resistance would remain unproven.
