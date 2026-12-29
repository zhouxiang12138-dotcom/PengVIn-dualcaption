"""Local only. Read individual subtitle strips from stdin, no files or network."""
import sys,base64,os,json,functools
from pathlib import Path
root=Path(__file__).resolve().parent
sys.path.insert(0,str(root/'deps'))
os.environ.update(OPENBLAS_NUM_THREADS='1',OMP_NUM_THREADS='1',MKL_NUM_THREADS='1')
import numpy as np
import onnxruntime as ort
import ctranslate2,sentencepiece
opt=ort.SessionOptions()
opt.intra_op_num_threads=2
opt.inter_op_num_threads=1
opt.add_session_config_entry("session.intra_op.allow_spinning","0")
rec=ort.InferenceSession(str(root/'rec.onnx'),opt,providers=['CPUExecutionProvider'])
chars=['']+rec.get_modelmeta().custom_metadata_map['character'].splitlines()+[' ']
key=rec.get_inputs()[0].name
sp=sentencepiece.SentencePieceProcessor(model_file=str(root/'mt/sentencepiece.model'))
mt=ctranslate2.Translator(str(root/'mt/model'),device='cpu',compute_type='int8',intra_threads=2)
@functools.lru_cache(maxsize=256)
def translate(text):
    tokens=sp.encode(text,out_type=str)
    result=mt.translate_batch([tokens],beam_size=2,max_decoding_length=min(144,len(text)*4+12),no_repeat_ngram_size=4)
    return ''.join(result[0].hypotheses[0]).replace('▁',' ').strip()
def recognize(data):
    a=np.frombuffer(base64.b64decode(data),np.uint8).reshape(48,-1,3)
    a=np.ascontiguousarray(a[:,:,::-1].transpose(2,0,1)[None],dtype=np.float32)/127.5-1.
    logits=rec.run(None,{key:a})[0][0]
    ids=np.argmax(logits,axis=1)
    keep=(ids!=0)&np.r_[True,ids[1:]!=ids[:-1]]
    if not keep.any():return ['',0]
    return [''.join(chars[i] for i in ids[keep]),round(float(logits.max(axis=1)[keep].mean())*100)]
for line in sys.stdin.buffer:
    try:
        cmd=line[:1];data=line[1:].strip()
        ans=recognize(data) if cmd==b'R' else [translate(data.decode()),100] if cmd==b'T' else ['ok',0]
    except Exception as e:
        ans=['',-1,type(e).__name__]
    print(json.dumps(ans,ensure_ascii=False),flush=True)
