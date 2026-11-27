"""声の文字起こしを読む（transcript.jsonl に、空だった分の transcript_retry.jsonl を足す）"""
import json
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
WORK = os.path.dirname(HERE)
HALLU = re.compile(r'(thank(s| you) for watching|^thank you\.?$|subtitl|transcript|©|to be continued)', re.I)


def load_transcripts(game):
    """{key: {'dur':秒, 'segs':[{s,e,t}]}}（声のない物は segs が空）"""
    a = os.path.join(WORK, 'audio', game)
    d = {}
    for r in map(json.loads, open(os.path.join(a, 'transcript.jsonl'), encoding='utf-8')):
        # 音楽だけの所で Whisper が作る決まり文句（無音らしさが少しでもあるもの）は捨てる
        d[r['key']] = dict(dur=r.get('dur', 0), segs=[
            s for s in r.get('segs', []) if s['t'] and s.get('nsp', 0) < 0.6
            and not (HALLU.search(s['t']) and s.get('nsp', 0) > 0.05)])
    rp = os.path.join(a, 'transcript_retry.jsonl')
    if os.path.exists(rp):
        for r in map(json.loads, open(rp, encoding='utf-8')):
            if d.get(r['key'], {}).get('segs'):
                continue
            segs = [s for s in r['segs'] if s['t'] and s['nsp'] < 0.1 and s['lp'] > -0.9 and not HALLU.search(s['t'])]
            # 同じ文の繰り返し（歌の繰り返しなど）はそのまま残す
            d[r['key']] = dict(dur=r.get('dur', 0), segs=segs)
    return d
