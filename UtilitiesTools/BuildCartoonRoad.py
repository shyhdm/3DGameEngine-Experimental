"""Build one short road model from three cuboids: a textured slab and two narrow black edges."""
from pathlib import Path
import argparse,json,struct

def build(texture:Path,output:Path,length=12.,width=8.):
    if length<=0 or width<=.3:raise ValueError('Invalid road dimensions')
    geometry=[]
    def box(name,lo,hi,material):
        a,y0,b=lo;c,y1,d=hi;g={'name':name,'material':material,'p':[],'n':[],'uv':[],'i':[]}
        faces=[([(a,y1,b),(a,y1,d),(c,y1,d),(c,y1,b)],(0,1,0)),([(a,y0,b),(c,y0,b),(c,y0,d),(a,y0,d)],(0,-1,0)),([(a,y0,b),(a,y1,b),(c,y1,b),(c,y0,b)],(0,0,-1)),([(a,y0,d),(c,y0,d),(c,y1,d),(a,y1,d)],(0,0,1)),([(a,y0,b),(a,y0,d),(a,y1,d),(a,y1,b)],(-1,0,0)),([(c,y0,b),(c,y1,b),(c,y1,d),(c,y0,d)],(1,0,0))]
        for points,normal in faces:
            offset=len(g['p'])//3
            for p in points:g['p'].extend(p);g['n'].extend(normal);g['uv'].extend([(p[0]+length*.5)/8.,(p[2]+width*.5)/8.])
            g['i'].extend([offset,offset+1,offset+2,offset,offset+2,offset+3])
        geometry.append(g)
    box('Textured_Road_Slab',(-length/2,-.06,-width/2),(length/2,0,width/2),0)
    box('Black_Edge_Left',(-length/2,-.10,-width/2-.06),(length/2,.04,-width/2+.06),1)
    box('Black_Edge_Right',(-length/2,-.10,width/2-.06),(length/2,.04,width/2+.06),1)
    binary=bytearray();views=[];accessors=[]
    def raw(data,target=None):
        binary.extend(b'\0'*((-len(binary))%4));v={'buffer':0,'byteOffset':len(binary),'byteLength':len(data)}
        if target:v['target']=target
        views.append(v);binary.extend(data);return len(views)-1
    def accessor(values,kind,width_,component,target):
        v=raw(struct.pack('<'+('f' if component==5126 else 'I')*len(values),*values),target);a={'bufferView':v,'componentType':component,'count':len(values)//width_,'type':kind}
        if kind=='VEC3':a['min']=[min(values[k::3]) for k in range(3)];a['max']=[max(values[k::3]) for k in range(3)]
        accessors.append(a);return len(accessors)-1
    primitives=[]
    for g in geometry:
        primitives.append({'attributes':{'POSITION':accessor(g['p'],'VEC3',3,5126,34962),'NORMAL':accessor(g['n'],'VEC3',3,5126,34962),'TEXCOORD_0':accessor(g['uv'],'VEC2',2,5126,34962)},'indices':accessor(g['i'],'SCALAR',1,5125,34963),'material':g['material'],'mode':4,'extras':{'component':g['name']}})
    imageView=raw(texture.read_bytes())
    def linear(c):return c/12.92 if c<=.04045 else ((c+.055)/1.055)**2.4
    materials=[{'name':'HandPainted_Asphalt','pbrMetallicRoughness':{'metallicFactor':0.,'roughnessFactor':1.,'baseColorTexture':{'index':0,'texCoord':0},'baseColorFactor':[1,1,1,1]}},{'name':'Black_Edge','pbrMetallicRoughness':{'metallicFactor':0.,'roughnessFactor':1.,'baseColorFactor':[*[linear(c/255.) for c in [20,27,23]],1]}}]
    document={'asset':{'version':'2.0','generator':'BuildCartoonRoad.py'},'scene':0,'scenes':[{'nodes':[0]}],'nodes':[{'name':'SpongeBob_Road','mesh':0,'extras':{'engine_road':{'version':1,'length':length,'width':width,'thickness':.06,'tile_m':8.}}}],'meshes':[{'name':'Short_Rectangular_Road','primitives':primitives}],'materials':materials,'images':[{'bufferView':imageView,'mimeType':'image/png','name':'Road_BaseColor'}],'textures':[{'source':0,'sampler':0}],'samplers':[{'magFilter':9729,'minFilter':9987,'wrapS':10497,'wrapT':10497}],'buffers':[{'byteLength':len(binary)}],'bufferViews':views,'accessors':accessors,'extras':{'dimensions_m':[length,.14,width+.12],'road_slab_thickness_m':.06,'black_edge_width_m':.12,'black_edge_height_m':.14,'black_edge_height_above_road_m':.04,'texture_tile_m':8,'long_axis':'X','up_axis':'Y','road_top_y':0,'cuboids':3,'triangles':36,'style':'SpongeBob animation reference, generated hand-painted road texture; two black cuboid edges, no pale shoulders'}}
    j=json.dumps(document,separators=(',',':')).encode();j+=b' '*((-len(j))%4);binary+=b'\0'*((-len(binary))%4)
    glb=struct.pack('<4sII',b'glTF',2,12+8+len(j)+8+len(binary))+struct.pack('<II',len(j),0x4e4f534a)+j+struct.pack('<II',len(binary),0x004e4942)+binary
    output.parent.mkdir(parents=True,exist_ok=True);output.write_bytes(glb)
    print(json.dumps({'model':str(output),'triangles':36,'cuboids':3,'bytes':len(glb),'dimensions_m':[length,.14,width+.12]}))
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--texture',type=Path,required=True);p.add_argument('--output',type=Path,required=True);p.add_argument('--length',type=float,default=12.);p.add_argument('--width',type=float,default=8.);a=p.parse_args();build(a.texture,a.output,a.length,a.width)
