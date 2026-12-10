import json
from shapely.geometry import box, Point
from shapely.ops import unary_union
R='/home/reuben/.var/app/io.tangencylabs.solidcraft/data/solidcraft/recovery/'
LA,LB,W,RO,H=20.0,12.0,2.0,6.0,18.0
def rounded_block(x0,y0,r):
    b=box(x0,y0,x0+60,y0+60)
    return b.difference(box(x0,y0,x0+r,y0+r)).union(Point(x0+r,y0+r).buffer(r,quad_segs=32))
def coords(p): return [[round(x,3),round(y,3)] for x,y in list(p.simplify(0.01).exterior.coords)[:-1]]
steps=[]; vol=0
for i,d in enumerate((1.5,2.0,3.0)):
    ox=i*32.0
    clip=box(ox-10,-10,ox+LA,LB)
    outer=rounded_block(ox,0,RO).intersection(clip)
    inner=rounded_block(ox+W,W,RO-W)
    wall=outer.difference(inner)
    fin=outer.buffer(d,quad_segs=32).difference(outer).intersection(clip)
    fin=max(fin.geoms,key=lambda g:g.area) if fin.geom_type!='Polygon' else fin
    nm=f"Coupon{i+1}"
    steps+=[{"command":"sketch.create","params":{"plane":"XY","name":f"{nm}Wall"}},
            {"command":"sketch.line","params":{"points":coords(wall),"closed":True}},
            {"command":"sketch.finish","params":{}},
            {"command":"solid.extrude","params":{"distance":H,"operation":"new","name":f"{nm}WallX"}},
            {"command":"body.rename","params":{"body":f"Body{i+1}","name":f"Fin{str(d).replace('.','_')}mm"}}]
    for k,z in enumerate((0,6,12)):
        steps+=[{"command":"sketch.create","params":{"plane":"XY","offset":z,"name":f"{nm}Fin{k}"}},
                {"command":"sketch.line","params":{"points":coords(fin),"closed":True}},
                {"command":"sketch.finish","params":{}},
                {"command":"solid.extrude","params":{"distance":3,"operation":"join","targets":[f"Fin{str(d).replace('.','_')}mm"],"name":f"{nm}FinX{k}"}}]
    for n in range(i+1):
        steps.append({"command":"solid.box","params":{"corner":[ox+12+n*2.5,-0.5,H-1],"length":1.2,"width":W+1,"height":1.5,"operation":"cut","targets":[f"Fin{str(d).replace('.','_')}mm"],"name":f"{nm}Mark{n}"}})
    vol+=wall.area*H+fin.area*9-(i+1)*1.2*W*1
steps.append({"command":"file.export_stl","params":{"path":R+"fakegps-pod/fin-test-coupon-r1.stl","quality":"fine"}})
steps.append({"command":"save","params":{"path":R+"fakegps-pod/fin-test-coupon.sc"}})
json.dump({"commands":steps},open(R+'coupon.json','w'))
print('expected volume',round(vol,1),'steps',len(steps))
