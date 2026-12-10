import json, math
from shapely.geometry import Polygon, Point, box
from shapely.ops import unary_union
R='/home/reuben/.var/app/io.tangencylabs.solidcraft/data/solidcraft/recovery/'
prm=[("H","30 mm"),("plate","2 mm"),("wall","2 mm"),("gap","1 mm"),("x0","2.25 mm"),("ang","5.6 deg"),
     ("XL","-36 mm"),("Yf","-16 mm"),("Yb","24 mm"),("Rl","6 mm"),("Rr","3 mm"),("cable_z","8 mm"),("cable_d","4.5 mm"),("cable_y","10 mm")]
V=dict(H=30,plate=2,wall=2,gap=1,x0=2.25,ang=math.radians(5.6),XL=-36,Yf=-16,Yb=24,Rl=6,Rr=3)
t=math.tan(V['ang']); c=math.cos(V['ang'])
def xr(Y,inset='0 mm'): return f"x0 - gap - ({inset})/cos(ang) - tan(ang) * ({Y})"
def outline(name,offset,inset,rl,rr):
    y0=f"Yf + {inset}"; y1=f"Yb - {inset}"
    pts=[[f"XL + {inset}",y0],[xr(y0,inset),y0],[xr(y1,inset),y1],[f"XL + {inset}",y1]]
    st=[{"command":"sketch.create","params":{"plane":"XY","offset":offset,"name":name}},
        {"command":"sketch.line","params":{"points":pts,"closed":True}}]
    for a,b,r in (("l4","l1",rl),("l1","l2",rr),("l2","l3",rr),("l3","l4",rl)):
        st.append({"command":"sketch.fillet","params":{"a":a,"b":b,"radius":r}})
    st.append({"command":"sketch.finish","params":{}}); return st
def bx(name,corner,l,w,h,op,tgt):
    return {"command":"solid.box","params":{"corner":corner,"length":l,"width":w,"height":h,"operation":op,"targets":[tgt],"name":name}}
Xp=-16.6; Zc=15.75; fw=-14.0; bosses=[(-31.5,18.0),(-5.5,18.0)]
s=[{"command":"parameters.add","params":{"name":n,"expression":e}} for n,e in prm]
s+=outline("PodSketch","plate","0 mm","Rl","Rr")
s+=[{"command":"solid.extrude","params":{"distance":"H - plate","name":"PodShell"}},
    {"command":"body.rename","params":{"body":"Body1","name":"Pod"}}]
s+=outline("CavitySketch","plate","wall","Rl - wall","Rr - wall")
s+=[{"command":"solid.extrude","params":{"distance":"H - plate - wall","operation":"cut","name":"Cavity"}},
    bx("PirRibLeft",[-33.5,fw-0.07,"plate"],round(Xp-12+33.5,3),4.07,"H - plate - wall","join","Pod"),
    bx("PirRibRight",[Xp+12,fw-0.07,"plate"],round(1.0-(Xp+12),3),4.07,"H - plate - wall","join","Pod")]
for i,(x,y) in enumerate(bosses):
    s.append({"command":"solid.cylinder","params":{"diameter":6,"height":"H - plate - wall","base":[x,y,"plate"],"operation":"join","targets":["Pod"],"name":f"Boss{i+1}"}})
s+=[bx("LensWindow",[Xp-11.9,-17,Zc-11.9],23.8,3.5,23.8,"cut","Pod"),
    {"command":"solid.cylinder","params":{"diameter":"cable_d","height":10,"base":[-5,"cable_y","cable_z"],"axis":"X","operation":"cut","targets":["Pod"],"name":"CableHole"}}]
for i,x in enumerate([Xp-14.5,Xp+14.5]):
    s.append({"command":"solid.cylinder","params":{"diameter":1.6,"height":4.5,"base":[x,fw-0.5,Zc],"axis":"Y","operation":"cut","targets":["Pod"],"name":f"PirPilot{i+1}"}})
for i,(x,y) in enumerate(bosses):
    s.append({"command":"solid.cylinder","params":{"diameter":1.6,"height":8,"base":[x,y,"plate - 0.1"],"operation":"cut","targets":["Pod"],"name":f"BossPilot{i+1}"}})
# base plate = pod outline + tongue
s+=outline("PlateSketch",0,"0 mm","Rl","Rr")
s+=[{"command":"solid.extrude","params":{"distance":"plate","operation":"new","name":"BasePlate"}},
    {"command":"body.rename","params":{"body":"Body2","name":"Base"}},
    {"command":"sketch.create","params":{"plane":"XY","name":"TongueSketch"}},
    {"command":"sketch.line","params":{"points":[[-5,-12],[24,-12],[24,20],[-5,20]],"closed":True}}]
for a,b in (("l4","l1"),("l1","l2"),("l2","l3"),("l3","l4")):
    s.append({"command":"sketch.fillet","params":{"a":a,"b":b,"radius":4}})
s+=[{"command":"sketch.finish","params":{}},
    {"command":"solid.extrude","params":{"distance":"plate","operation":"join","targets":["Base"],"name":"Tongue"}},
    {"command":"sketch.create","params":{"plane":"XY","offset":"plate","name":"LipSketch"}},
    {"command":"sketch.line","params":{"points":[["XL + wall + 0.2 mm",-6],["XL + wall + 1.6 mm",-6],["XL + wall + 1.6 mm",7],["XL + wall + 0.2 mm",7]],"closed":True}},
    {"command":"sketch.line","params":{"points":[[xr("-6 mm","wall + 0.2 mm"),-6],[xr("13 mm","wall + 0.2 mm"),13],[xr("13 mm","wall + 1.6 mm"),13],[xr("-6 mm","wall + 1.6 mm"),-6]],"closed":True}},
    {"command":"sketch.finish","params":{}},
    {"command":"solid.extrude","params":{"distance":1.5,"operation":"join","targets":["Base"],"name":"LocatingLip"}},
    bx("XiaoPad",[-24.0,4,"plate"],12.6,15,1.5,"join","Base"),
    bx("XiaoFenceFront",[-28.1,-0.5,"plate"],20.8,1.2,4.5,"join","Base"),
    bx("XiaoFenceLeft",[-28.1,-0.5,"plate"],1.2,13.5,4.5,"join","Base"),
    bx("XiaoFenceRight",[-8.5,-0.5,"plate"],1.2,13.5,4.5,"join","Base")]
for i,(x,y) in enumerate(bosses):
    s.append({"command":"solid.hole","params":{"position":[x,y,0],"direction":[0,0,1],"clearance":"M2","head":"ISO 10642","depth":"plate","targets":["Base"],"name":f"PlateScrew{i+1}"}})
# reference parts: clock end as the fitted line + front arc (simple), PIR, XIAO
s+=[{"command":"sketch.create","params":{"plane":"XY","offset":3,"name":"ClockSketch"}},
    {"command":"sketch.line","params":{"points":json.load(open('geom.json'))['clock'],"closed":True}},{"command":"sketch.finish","params":{}},
    {"command":"solid.extrude","params":{"distance":40,"operation":"new","name":"RefClock"}},
    {"command":"body.rename","params":{"body":"Body3","name":"REF_Clock"}},
    {"command":"solid.box","params":{"corner":[Xp-16.25,fw+4,3.5],"length":32.5,"width":1.6,"height":24.5,"operation":"new","body_name":"REF_PIR_PCB","name":"RefPirPcb"}},
    {"command":"solid.box","params":{"corner":[Xp-11.65,-21,Zc-11.65],"length":23.3,"width":11.0,"height":23.3,"operation":"new","body_name":"REF_PIR_Lens","name":"RefPirLens"}},
    {"command":"solid.box","params":{"corner":[-26.6,1,3.5],"length":17.8,"width":21,"height":5,"operation":"new","body_name":"REF_XIAO","name":"RefXiao"}},
    {"command":"appearance.assign","params":{"bodies":["REF_Clock"],"color":"#7a4a2a"}},
    {"command":"appearance.assign","params":{"bodies":["REF_PIR_PCB","REF_XIAO"],"color":"#2f8f4f"}},
    {"command":"appearance.assign","params":{"bodies":["REF_PIR_Lens"],"color":"#f2f2f2"}},
    {"command":"appearance.assign","params":{"bodies":["Pod"],"color":"#3a3a3a"}},
    {"command":"appearance.assign","params":{"bodies":["Base"],"color":"#5a5a5a"}},
    {"command":"inspect.interference","params":{"bodies":["Pod","Base","REF_Clock","REF_PIR_PCB","REF_PIR_Lens","REF_XIAO"],"exclude_pairs":[["REF_PIR_PCB","REF_PIR_Lens"]]}}]
json.dump({"commands":s},open(R+'rebuild3.json','w'))
# expectations
def rr(inset,rl,rrr):
    xf=V['x0']-V['gap']-inset/c-t*(V['Yf']+inset); xb=V['x0']-V['gap']-inset/c-t*(V['Yb']-inset)
    P=Polygon([(V['XL']+inset,V['Yf']+inset),(xf,V['Yf']+inset),(xb,V['Yb']-inset),(V['XL']+inset,V['Yb']-inset)])
    # approximate fillets by rounding with buffers per radius (left/right differ): erode/dilate min radius then patch
    return P
pod=rr(0,8,3); cav=rr(2,6,1)
corner=lambda r:(4-math.pi)*r*r/4  # area removed by a 90deg fillet
podA=pod.area-2*corner(8)-2*corner(3)*1.0; cavA=cav.area-2*corner(6)-2*corner(1)
adds=unary_union([box(-35,fw-0.07,Xp-12,fw+4),box(Xp+12,fw-0.07,1.0,fw+4)]+[Point(x,y).buffer(3,quad_segs=64) for x,y in bosses]).intersection(cav).area
podV=podA*28-cavA*26+adds*26-(23.8**2*2+2*12.5*8.5+2*5*6+2*math.pi*.64*5+2*math.pi*.64*7.9)
print('pod approx',round(podV))
