# audio/<game>/wav/*.wav を Whisper large-v3 で英語の文字に起こす → audio/<game>/transcript.jsonl（使い方: python transcribe.py kq5）（1 行 1 ファイル）
# 途中から再開できる（済んだものは飛ばす）
import os, sys, json, time
os.environ.setdefault('HF_HUB_DISABLE_IMPLICIT_TOKEN', '1')
os.environ['HF_TOKEN'] = ''
from faster_whisper import WhisperModel

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
GAME = sys.argv[1] if len(sys.argv) > 1 else 'kq5'
WAV = os.path.join(ROOT, 'audio', GAME, 'wav')
OUT = os.path.join(ROOT, 'audio', GAME, 'transcript.jsonl')

PROMPTS = {'kq7': ("Rosella, Valanice, Malicia, Edgar, King Otar, Etheria, Eldritch, Falderal, Ooga Booga, Daventry, "
          "Archduke Fifi le Yip, Lord Vulcanix, the Troll King, Mathilde, Attis, Ceres, Mab, Titania, Oberon, "
          "Count Tsepish, Dr. Mort Cadaver, the Boogeyman, Fernando, Ersatz, Cornucopia, Hogarth, the Jackalope.")}
PROMPTS['kq7r'] = PROMPTS['kq7']
PROMPT = PROMPTS.get(GAME) or ("King Graham, Cedric, Crispin, Mordack, Manannan, Princess Cassima, Prince Alexander, Daventry, Serenia, "
          "Queen Icebella, Sir Greywolf, Prince Herbert, Princess Alicia, Queen Beetrice, King Antony, Amanda, "
          "Rosella, Valanice, Dink, the Willow Tree, the Gypsy, Madame Mushka, the Toymaker, the Harpies, the yeti.")

def main():
    done = set()
    if os.path.exists(OUT):
        for line in open(OUT, encoding='utf-8'):
            try:
                done.add(json.loads(line)['key'])
            except Exception:
                pass
    files = sorted(f[:-4] for f in os.listdir(WAV) if f.endswith('.wav'))
    todo = [k for k in files if k not in done]
    print('todo', len(todo), 'done', len(done), flush=True)
    m = WhisperModel('large-v3', device='cuda', compute_type='float16')
    t0 = time.time()
    with open(OUT, 'a', encoding='utf-8') as f:
        for n, k in enumerate(todo):
            try:
                segs, info = m.transcribe(os.path.join(WAV, k + '.wav'), language='en', beam_size=5,
                                          initial_prompt=PROMPT, vad_filter=True,
                                          vad_parameters=dict(min_silence_duration_ms=500),
                                          condition_on_previous_text=False)
                segs = [dict(s=round(s.start, 2), e=round(s.end, 2), t=s.text.strip(),
                             nsp=round(s.no_speech_prob, 3), lp=round(s.avg_logprob, 3)) for s in segs]
                rec = dict(key=k, dur=round(info.duration, 2), segs=segs)
            except Exception as e:
                rec = dict(key=k, err=str(e)[:200])
            f.write(json.dumps(rec, ensure_ascii=False) + '\n')
            f.flush()
            if n % 100 == 0:
                print(n, k, round(time.time() - t0), flush=True)
    print('done', flush=True)

if __name__ == '__main__':
    main()
