# Crash patterns and fixes

Generalised from crashes and code reviews in a 40-module plugin.

## 1. Index out of range (the most common)

One released module crashed about 4 seconds after Rack started: during a fill, the step index came from one pattern and
was used on another, shorter one.

```cpp
bool accent = pattern.accents[step];                                        // crashes
bool accent = !pattern.accents.empty()
           && pattern.accents[step % (int) pattern.accents.size()];         // safe for step >= 0
```

- Use the length of the container being read, not of a related one.
- For negative values: `((i % n) + n) % n`, with `n > 0`.
- Clamp indexes that come from params, CV or JSON before using them on `params[]`, `inputs[]` or arrays.
- Loop to the real size: `for (int i = 0; i < count && i < (int) voices.size(); i++)`.
- `buffer[N]` with `i <= N` is one too many. Wrap a ring index right after incrementing it.

## 2. Empty container underflow

`v.size() - 1` on an empty vector is a huge number, because the size is unsigned.

```cpp
if (!slices.empty()) {
    int last = (int) slices.size() - 1;
    int i = clamp((int) std::round(scan * last), 0, last);
}
```

## 3. Division or modulo by zero

Integer `% 0` or `/ 0` crashes. Float division gives infinity or NaN, which then spreads through filters and feedback.

- Guard loop lengths, sequence lengths, clock multipliers and rates: `std::max(1, length)`.
- `random::u32() % (n - k)`: check that `n - k > 0`.
- Convert to float only after the guard.

## 4. Null module in widgets

`module` is null in the module browser and in library screenshots. Check it in `draw()`, `step()`, the context menu and in
any widget that reads the module, including widgets referred to by another widget (`other && other->module`).
Draw the static parts before the check, or the preview is blank.

## 5. Two variables for one length

When a buffer and a separate `recordedLength` disagree, playback reads past the end:

```cpp
int n = std::min(recordedLength, (int) buffer.size());
if (n > 0) {
    int a = (((int) pos % n) + n) % n;   // also right for reverse playback
    int b = (a + 1) % n;
}
```

## 6. Threads

- `process()` runs on the audio thread while `draw()`, `step()` and menu actions run on the UI thread at the same time.
  Resizing a vector on one side while the other reads it crashes at random.
- Do not lock or allocate in `process()`. To hand over a new buffer, use one pending slot and a flag:

  ```cpp
  std::vector<float> active, pending;      // active belongs to process(), pending to the UI thread while ready is false
  std::atomic<bool> ready{false};

  void setBuffer(std::vector<float> data) {               // UI thread
      if (ready.load(std::memory_order_acquire)) return;  // last one not taken yet; try again later
      pending = std::move(data);                          // the old buffer is freed here, not on the audio thread
      ready.store(true, std::memory_order_release);
  }
  // at the start of process():
  if (ready.load(std::memory_order_acquire)) {
      std::swap(active, pending);
      ready.store(false, std::memory_order_release);
  }
  ```

  `draw()` must not read `active`. Give it its own copy, or values stored in atomics.
- Stop and join worker threads in the destructor.

## 7. Uninitialised members

Give every member a default value. Uninitialised state often works on one system and fails on another.

## Review checklist

- [ ] Every index has a proven range
- [ ] Every denominator and modulo has a proven non-zero value
- [ ] No `size() - 1` without an empty check
- [ ] Every `module` access in a widget handles null
- [ ] Every member has a default
- [ ] Loaded JSON values are clamped
- [ ] No allocation, file access or locks in `process()`
- [ ] Threads end in the destructor

Text searches only find candidates; read each one:

```bash
grep -rnE 'size\(\) *- *1' src/
grep -rnE '%[^=]' --include='*.cpp' src/
grep -rnE '^\s*(float|int|bool) \w+;' --include='*.cpp' --include='*.hpp' src/
```
