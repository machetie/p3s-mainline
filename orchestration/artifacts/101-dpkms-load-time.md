# 101: why loading the external monitor modules takes about 0.7 s

## Answer

The time is not spent in the display modules. `insmod p3s_dp.ko` does not return until **the haptics
driver has finished its asynchronous probe**.

- `do_init_module()` calls `async_synchronize_full()` unless the module was loaded with `async_probe`
  (`src/wt-merged9/kernel/module/main.c:3149-3150`; the parameter is parsed at `:3383`). It waits for all
  asynchronous work in the system (`kernel/async.c:282`), not only the module's own.
- `cs40l25` probes asynchronously (`drivers-oot/cs40l25/cs40l25.c:1304`, comment: "Loading the firmware over
  I2C takes about a second"). The probe loads the firmware and wavetable (`:923-940`).

Confidence: high. The mechanism is from source and the timing from both logs. The blocked stack itself was not
observed on the phone.

## Evidence (seconds since boot)

| event | userspace-fix.log | bootfast1.log |
|---|---|---|
| haptics service starts | 8.593 | 6.106 |
| `p3s_dp: loaded` (end of p3s_dp init) | 9.446 | 7.004 |
| `cs40l25-haptics` input registered (probe ending) | 10.148 | 7.609 |
| haptics service finished | 10.169 | 7.613 |
| dpkms `1920x1080 buffer` message | 10.217 | 7.661 |
| loaded to haptics registered | 0.702 | 0.605 |
| haptics registered to buffer message | 0.069 | 0.052 |

Proven by the logs: in both boots the buffer message follows the end of the haptics probe by 52 to 69 ms,
although the start of the gap differs by 2.4 s between the boots.
Inferred: the link between the two is `async_synchronize_full()`.

## Candidates, ranked

| # | candidate | estimate | status |
|---|---|---|---|
| 1 | p3s_dp's `do_init_module` waiting for the cs40l25 async probe (above) | 0.61 to 0.70 s | source plus correlation |
| 2 | Everything after the wait: shell `lsmod`/`grep`, insmod of dpkms, `dma_alloc_wc` of 8 MB from CMA, `memset` (`dp/p3s_dpkms.before-slice5/backend_decon2.c:115,397`) | 0.05 to 0.07 s together | upper bound from logs; split not measured |
| 3 | CMA page migration, `lru_cache_disable`, `synchronize_rcu` | inside row 2 | cannot explain 0.7 s |
| 4 | HPD/AUX probing with timeouts | 0 | not in the init path; first "sink not connected" comes 180 ms after probe (7.843) |
| 5 | Frame interrupt check, `msleep(10)` loop (`backend_decon2.c:332`) | 0 | runs on enable, not in init |
| 6 | Module dependency loading | 0 | `insmod` loads none; p3s_dp is already live |
| 7 | Tail of `p3s_dp_init` after "loaded" | ~0 | `dp/p3s_dp/p3s_dp.c:3471-3473`: `return 0` follows the message |
| 8 | Wi-Fi/PCIe and udev contention | none needed | PCIe stages ended before p3s_dp loaded; brcmfmac starts after the haptics finish |

## Matching source snapshot

The phone's `p3s_dpkms.ko` equals `out/extmods-merged8a/p3s_dpkms.ko` (`cmp`). Its parameters have `vblank`
and no `panel`, so it matches `dp/p3s_dpkms.before-slice5` (the only snapshot without `panel`). This rests on
the feature set; it was not rebuilt and compared. It does not affect the fix, which changes no module.

## Fix

`patches/dpkms-load-time/0001-p3s-niri-pre-async-probe.patch`, against `staging/panel-kms/p3s-niri-pre`: add
`async_probe` to the `insmod` of `p3s_dp` and `p3s_dpkms`, on both the panel KMS and the fallback path.
**Both are needed**: with only the first, the second insmod would do the same wait.

Works with any module snapshot, including live `dp/p3s_dpkms`. Nothing to compile. `git apply --check` and
`sh -n` pass. Not run on arm64 or the phone. Not installed.

Expected: `p3s-niri-pre` finishes about 0.6 to 0.7 s earlier in boots like these two. The saving depends on
how long the haptics probe is still running when the script starts.

## Risk

- Monitor hotplug: none expected. `async_probe` only skips the wait after module init and makes drivers
  without an explicit probe type probe asynchronously. The dpkms platform drivers set
  `PROBE_FORCE_SYNCHRONOUS` (`dp/p3s_dpkms/drv.c:744,900`), so the `device_is_bound()` check in init still
  holds. p3s_dp registers no driver. Detection and hotplug paths are unchanged.
- Ordering: the wait used to make Denial start after the haptics input device existed. With the fix Denial can
  start before it. Anything that looks for the haptics device only once at startup would miss it. No haptics
  reference was found in `staging/denial`. Check vibration after a trial boot.
- The panel KMS path (`panel=1`) takes the display over. It is forced synchronous too, but was not tested.

## Confirming on the phone

1. Read-only, no reboot. The same ordering should hold in every stored boot:

        for b in 0 -1 -2 -3 -4; do echo "== $b"; journalctl -b $b -k -o short-monotonic |
          grep -E 'p3s_dp: loaded|cs40l25-haptics as|x1080 buffer'; done

   Buffer message within about 0.1 s after the haptics line whenever "loaded" precedes it: confirms.
   A large gap with the haptics line before "loaded", or long after the buffer: refutes.

2. Direct proof, one boot with a changed kernel command line (use the recovery trial image, not boot):
   add `initcall_debug ignore_loglevel`, then

        journalctl -b -k -o short-monotonic | grep -E 'p3s_dp_init|p3s_dpkms_init|0-0040|x1080 buffer'

   `initcall p3s_dp_init ... returned 0 after` a few ms, the cs40l25 probe line about 0.6 s later, then
   `calling p3s_dpkms_init`: confirmed. A `p3s_dp_init` duration near 0.7 s: refuted, the time is inside p3s_dp.
   A long `p3s_dpkms_init`: refuted, the time is in dpkms. The extra logging shifts timings somewhat.

3. Stack view, if wanted (check `zcat /proc/config.gz | grep FUNCTION_GRAPH` first): command line
   `ftrace=function_graph ftrace_graph_filter=async_synchronize_full`, then read
   `/sys/kernel/tracing/trace`. A call of about 600,000 us from insmod confirms; all calls short refutes.

4. After installing the patch for a trial: repeat command 1. The buffer message should follow "loaded" within
   about 0.1 s, before the haptics line. If the gap stays, the cause is elsewhere.
