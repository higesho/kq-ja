# 文字起こしが空だった声（音楽・効果音つき）を VAD なしで起こし直す
# 使い方: python transcribe_retry.py kq5 → audio/<game>/transcript_retry.jsonl
import json
import os
import sys
os.environ.setdefault('HF_HUB_DISABLE_IMPLICIT_TOKEN', '1')
os.environ['HF_TOKEN'] = ''
from faster_whisper import WhisperModel
from transcribe import PROMPT

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
GAME = sys.argv[1] if len(sys.argv) > 1 else 'kq5'
A = os.path.join(ROOT, 'audio', GAME)


def main():
    empty = [r['key'] for r in map(json.loads, open(os.path.join(A, 'transcript.jsonl'), encoding='utf-8'))
             if not r.get('segs') and r.get('dur', 0) >= 0.8]
    print('retry', len(empty), flush=True)
    m = WhisperModel('large-v3', device='cuda', compute_type='float16')
    with open(os.path.join(A, 'transcript_retry.jsonl'), 'w', encoding='utf-8') as f:
        for k in empty:
            segs, info = m.transcribe(os.path.join(A, 'wav', k + '.wav'), language='en', beam_size=5,
                                      initial_prompt=PROMPT, vad_filter=False, condition_on_previous_text=False)
            segs = [dict(s=round(s.start, 2), e=round(s.end, 2), t=s.text.strip(),
                         nsp=round(s.no_speech_prob, 3), lp=round(s.avg_logprob, 3)) for s in segs]
            f.write(json.dumps(dict(key=k, dur=round(info.duration, 2), segs=segs), ensure_ascii=False) + '\n')
            f.flush()
    print('done', flush=True)


if __name__ == '__main__':
    main()
