import numpy as np, json
from PIL import Image
from scipy import ndimage as nd
im=np.asarray(Image.open('clock-top-photo.jpg').convert('RGB')).astype(float)
lum=nd.gaussian_filter(0.299*im[...,0]+0.587*im[...,1]+0.114*im[...,2],3)
def first(arr,th=155,run=25):
    m=arr<th
    c=np.convolve(m,np.ones(run),'valid')
    i=np.argmax(c>=run)
    return i if c[i]>=run else None
pts=[]
# left side & curves: scan rows, from x=1000 rightwards
for y in range(600,1800,10):
    i=first(lum[y,1000:1750]); 
    if i is not None: pts.append(('row',int(1000+i),y))
# top edge near corner: scan cols downward from y=450
for x in range(1250,1700,10):
    i=first(lum[450:900,x]); 
    if i is not None: pts.append(('colT',x,int(450+i)))
# bottom curve: scan cols upward from y=1900 for x<1700
for x in range(1260,1700,10):
    col=lum[1300:1900,x][::-1]; i=first(col)
    if i is not None: pts.append(('colB',x,int(1899-i)))
json.dump(pts,open('pts.json','w'))
for p in pts[::4]: print(p)
