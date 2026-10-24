"""Generate a deterministic R16 terrain with separate rolling hills around a map edge.
The central area is exactly flat; asset paths in the JSON are relative to Assets.
"""
import argparse,array,bisect,json,math,random,sys
from pathlib import Path

def make_hills(width,length,seed=7921,spacing=1050.0):
    rng=random.Random(seed);sides=[]
    layers=[((130,290),(280,460),(480,660),(.68,.90),0.0),
            ((700,930),(130,230),(500,680),(.63,.86),.35),
            ((1290,1490),(35,85),(420,570),(.48,.72),-.25)]
    for side,extent in enumerate((length,length,width,width)):
        count=max(4,math.ceil(extent/spacing));step=extent/count;hills=[]
        for layer,(inset,amplitude,across,radius,phase) in enumerate(layers):
            for i in range(count):
                hills.append(dict(layer=layer,along=-extent*.5+(i+.5+phase+rng.uniform(-.12,.12))*step,
                    inset=rng.uniform(*inset),height=rng.uniform(*amplitude),across=rng.uniform(*across),radius=rng.uniform(*radius)*step))
        hills.sort(key=lambda h:h['along']);sides.append((step,hills))
    return sides

def height(x,z,width,length,sides):
    distances=(width*.5-x,width*.5+x,length*.5-z,length*.5+z)
    if min(distances)>2100:return 0.0
    total=0.0
    for side,(step,hills) in enumerate(sides):
        distance=distances[side]
        if distance>2100 or distance < -700:continue
        along=z if side<2 else x;value=0.0
        q=(distance-700)/1300
        if abs(q)<1:value+=5*(1-q*q)**2
        first=bisect.bisect_left(hills,along-step,key=lambda h:h['along'])
        last=bisect.bisect_right(hills,along+step,key=lambda h:h['along'])
        for hill in hills[first:last]:
            q=((distance-hill['inset'])/hill['across'])**2+((along-hill['along'])/hill['radius'])**2
            if q<1:value+=hill['height']*(1-q)**2
        total+=value*value
    return math.sqrt(total)

def generate(output,width=33280.0,length=33280.0,center_x=640.0,center_z=640.0,map_size=34560.0,resolution=2049,seed=7921):
    if min(width,length)<=3200 or resolution<33 or resolution>4097 or map_size<max(width+2*abs(center_x),length+2*abs(center_z)):raise ValueError('Invalid map extent or sampling resolution')
    sides=make_hills(width,length,seed);samples=array.array('H');maximum=0;nonzero=0
    for row in range(resolution):
        z=(row/(resolution-1)-.5)*map_size-center_z
        for column in range(resolution):
            x=(column/(resolution-1)-.5)*map_size-center_x
            value=round(height(x,z,width,length,sides)*100)
            if not 0<=value<=65535:raise ValueError('Height exceeds R16 range')
            samples.append(value);maximum=max(maximum,value);nonzero+=value!=0
    if sys.byteorder!='little':samples.byteswap()
    output=Path(output);output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(samples.tobytes())
    config=dict(type='heightmap_r16',file='Data/Terrains/'+output.name,resolution=resolution,size_m=map_size,meters_per_unit=.01,height_offset=0,sample_spacing=1.25,
        authoring=dict(kind='boundary_hills',version=2,seed=seed,width=width,length=length,center=[center_x,center_z],inner_band_m=2100,rows=3,hill_count=sum(len(h) for _,h in sides),peak_height_m=maximum/100))
    output.with_suffix('.json').write_text(json.dumps(config,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(dict(hills=config['authoring']['hill_count'],peak_m=maximum/100,nonzero_samples=nonzero,total_samples=len(samples),bytes=len(samples)*2)))
    return config

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--output',required=True,type=Path);p.add_argument('--seed',type=int,default=7921);args=p.parse_args();generate(args.output,seed=args.seed)
