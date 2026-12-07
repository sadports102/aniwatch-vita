#!/usr/bin/env python3
"""Adapt the pinned upstream decoder's VOD transport to our existing reader."""
import pathlib, re, sys
p=pathlib.Path(sys.argv[1]); src=p.read_text()
anchor=r'(static\s+int\s+vod_get\s*\(\s*Tsp\s*\*t\s*,\s*uint64_t\s+off\s*,\s*uint64_t\s+end\s*,\s*VodData\s+fn\s*,\s*void\s*\*ctx\s*,\s*int\s*\*status\s*\)\s*\{)'
if len(re.findall(anchor,src)) != 1: raise SystemExit('Upstream vod_get signature changed; refusing to patch')
if 'Aniwatch experiment: all VOD bytes' in src: raise SystemExit('Source already patched')
bridge='''
    /* Aniwatch experiment: all VOD bytes come from the verified 4.9.9 reader. */
    extern uint64_t aniwatch_native_size(void);
    extern int aniwatch_native_read(uint64_t, uint8_t *, size_t);
    t->vod_total = aniwatch_native_size();
    t->vod_last_status = *status = 206;
    uint64_t limit = end && end < t->vod_total ? end : t->vod_total;
    while (!stopping(t) && off < limit) {
        size_t want = limit - off < CHUNK ? (size_t)(limit - off) : CHUNK;
        int got = aniwatch_native_read(off, t->rbuf, want);
        if (stopping(t)) return -1;
        if (got < 0 || (size_t)got != want) {
            set_error_kind(t, TSP_ERRK_NET, "Aniwatch cache read failed");
            return -1;
        }
        off += (uint64_t)got;
        if (fn(t, ctx, t->rbuf, (size_t)got)) break;
    }
    return 0;
'''
# Leave the upstream code in place behind the unconditional bridge; no upstream HTTP request can run.
out=re.sub(anchor,lambda m:m[0]+'\n    {\n'+bridge+'\n    }\n',src,count=1)
# The brace scope avoids collisions with upstream variables. Output in build tree, not checkout.
# Require actual A/V lateness and a meaningful sample before VOD catch-up.
# Paused/buffering wall time may otherwise trigger a false slow-decoder decision.
# Leave memory-error recovery, high-frame-rate handling and decoder calls intact.
checks = {
    'if (t->cu_minq >= 1000 && want > t->catchup) {':
        'if (t->cu_minq >= 1000 && want > t->catchup &&\n'
        '            (!t->vod || (!t->paused && !t->buffering && t->late_ms >= 150 && t->cu_units >= 24))) {',
    '} else if (t->catchup && t->cu_minq < 200) {':
        '} else if (t->catchup && (t->cu_minq < 200 ||\n'
        '                   (t->vod && !t->paused && !t->buffering && t->late_ms < 50))) {'
}
for old, new in checks.items():
    if out.count(old) != 1: raise SystemExit('Upstream catch-up logic changed; refusing to patch')
    out = out.replace(old, new, 1)
# SDL owns the display; frame data is synchronously copied before the next UI call.
# No vita2d drawing has been submitted, so do not call its uninitialised context.
old = 'vita2d_wait_rendering_done();'
if out.count(old) != 1: raise SystemExit('Unexpected upstream GPU wait')
out=out.replace(old,'/* SDL adapter owns frame copies; no vita2d GPU commands outstanding. */',1)
old='plog("tsp: thread did not stop (0x%08X), leaking the player", (unsigned)r);'
if out.count(old)!=1: raise SystemExit('Unexpected stop failure path')
out=out.replace(old,old+'\n            extern void aw_hd_stop_failed(void); aw_hd_stop_failed();',1)
# Wrap only audio output calls, after upstream headers are included.
out=re.sub(r'\bsceAudioOutOutput\s*\(', 'aw_hd_audio_output(', out)
anchor='#include <psp2/audioout.h>'
if out.count(anchor)!=1: raise SystemExit('Unexpected audio include')
out=out.replace(anchor,anchor+'\nextern int aw_hd_audio_output(int, const void *);',1)
# Only the adapter's validated native-resolution / 720p candidates force HD.
# Preserve allocation calculations and all decoder calls from pinned upstream.
old = 't->internal = mbs > MBS_720P || t->force_internal;'
if out.count(old)!=1: raise SystemExit('Upstream decoder choice changed')
out=out.replace(old, 'extern int aw_hd_force_internal(int,int,int);\n    '+old+
    '\n    if (aw_hd_force_internal(w,h,refs)) {\n'
    '        t->internal = 1;\n'
    '        plog("AW396 forcing internal HD at %dx%d refs=%d",w,h,refs);\n'
    '    }',1)
pathlib.Path(sys.argv[2]).write_text(out)
