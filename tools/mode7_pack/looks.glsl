/* The looks of a Mode 7 pack (docs/GPU_HD_MODE7.md): the fragment shader that
 * goes into the player's pack, not into the app. hd_gpu.c puts the #version and
 * its HD_ defines before it and sets the uniforms. Without a pack the renderer
 * uses its own shader, which knows none of these. */
#ifdef HD_FP64
double canonical(double v){double n=floor(v+0.5LF);return abs(v-n)<=max(1048576.0LF,abs(v))*1.7763568394002505e-15LF?n:v;}
#endif
uniform usampler2D native_plane,object_plane,palette_plane;
uniform isampler2D metadata;uniform usampler2DArray picture,tilemaps;
uniform usampler2D affine_plane,overlay_plane;uniform isampler2D coordinate_plane;
uniform usampler2D art_cells,art_tiles;uniform int art_layer,art_soft;uniform ivec4 look;
uniform ivec2 requested,output_size;uniform int scale,sampling,brightness_truncate;out vec4 result;
int fd(int n,int d){return n>=0?int(uint(n)/uint(d)):-1-int(uint(-(n+1))/uint(d));}
int coord(int o,int step,int row,int x,int sx,int sy){int q=o+x*step;int b=fd(q,256);
return b+fd((q-b*256)*scale+sx*step+sy*row,256*scale);}
bool cond(int m,bool inside){return m==3||(m==1&&!inside)||(m==2&&inside);}
uint word(int address,int layer){return texelFetch(picture,ivec3(address&255,(address>>8)&127,layer),0).r;}
uint fetch_index(ivec2 t,int control,int layer,ivec4 m,ivec4 o){bool outside=any(lessThan(t,ivec2(0)))||any(greaterThanEqual(t,ivec2(1024)));
if(outside&&(control&128)!=0&&(control&64)==0)return 0u;ivec2 p=t&1023;
int tile=outside&&(control&128)!=0?0:int(word((p.y/8)*128+p.x/8,layer)&255u);
if(m.x>0&&!(outside&&(control&128)!=0)){ivec2 cell=((t+o.xy)>>3)&(m.yz-1);tile=int(texelFetch(tilemaps,ivec3(cell,m.x-1),0).r);}
return word(tile*64+(p.y&7)*8+(p.x&7),layer)>>8;}
uint color(uint p,uvec4 object,int y){uint layer=(p>>8)&15u;if(layer==0u&&(texelFetch(metadata,ivec2(5,y),0).z&1)!=0){uint i=p&255u;return ((i&7u)<<2)|((i&56u)<<4)|((i&192u)<<7);}return layer==4u||layer==6u?object.g:texelFetch(palette_plane,ivec2(int(p&255u),y),0).r;}
ivec3 art_at(ivec2 t,int control,int soft){bool outside=any(lessThan(t,ivec2(0)))||any(greaterThanEqual(t,ivec2(1024)));if(outside&&(control&128)!=0)return ivec3(0);
ivec2 p=t&1023;int n=int(texelFetch(art_cells,p>>3,0).r)-1;if(n<0)return ivec3(0);
ivec4 d=ivec4(texelFetch(art_tiles,ivec2((n%256)*8+(p.x&7),(n/256)*8+(p.y&7)),0));ivec3 v=d.rgb-128;
if(soft==0||d.a==0||(d.a==64&&soft<3))return v;return soft>=2&&d.a==128?(v+2)>>2:(v+1)>>1;}
  /* Sprites with rounded corners: the Scale2x rule, twice. */
uvec2 ob(ivec2 p){uvec2 o=texelFetch(object_plane,clamp(p,ivec2(0),requested/scale-1),0).rg;return (o.r&255u)!=0u?o:uvec2(0u);}
uvec2 corner(uvec2 c,uvec2 h,uvec2 v,uvec2 h2,uvec2 v2){return h==v&&h!=v2&&v!=h2?h:c;}
uvec2 ob2(ivec2 q){ivec2 n=q>>1,d=(q&1)*2-1;return corner(ob(n),ob(n+ivec2(d.x,0)),ob(n+ivec2(0,d.y)),ob(n-ivec2(d.x,0)),ob(n-ivec2(0,d.y)));}
uvec2 ob4(ivec2 q){ivec2 n=q>>1,d=(q&1)*2-1;return corner(ob2(n),ob2(n+ivec2(d.x,0)),ob2(n+ivec2(0,d.y)),ob2(n-ivec2(d.x,0)),ob2(n-ivec2(0,d.y)));}
void rgb(uint c){result=vec4(vec3((c>>16)&255u,(c>>8)&255u,c&255u)/255.0,1.0);}
#ifdef HD_FIXED
  /* A map drawn as the inside of a ball enlarges each row more than the last,
   * until rows near the bottom stand still and then run backwards. Below the
   * row the map turns about (`home`), let the enlarging level off instead:
   * `bend` 1 keeps part of the curve, 2 little of it. 3 goes on as the flat ground
   * that touches the ball at that row, in true perspective: enlarging by
   * 1/(1+u/h) keeps every straight line straight and has no kink there. Everything is read from
   * two rows' own numbers, so it follows the game. Only for a map that is not
   * turned and curves that strongly inwards. On flat ground, even seen from low
   * as from the plane, the enlarging slows down towards the viewer instead.
   * t: place on the map, y: row of the picture, a: the row's step, 256 a dot. */
vec2 unbend(vec2 t,float y,float a,int bend){int rows=requested.y/scale;ivec2 r=ivec2(rows*9/16,rows*7/8);
ivec4 p=texelFetch(metadata,ivec2(1,r.x),0),q=texelFetch(metadata,ivec2(1,r.y),0);
int turned=p.w|q.w|texelFetch(metadata,ivec2(2,r.x),0).x|texelFetch(metadata,ivec2(2,r.y),0).x,d=p.z-q.z;
if(turned!=0||d<40)return t;
float column=round(float(q.x-p.x)/float(d));int home=int(round(float(q.y-p.y+p.z*r.x-q.z*r.y)/float(d)));
if(home<rows/2||home>rows-40||home<65||y<=float(home))return t;
int far=texelFetch(metadata,ivec2(1,home-64),0).z,kind=texelFetch(metadata,ivec2(0,home-64),0).x;
if((kind!=3&&kind!=4)||far-texelFetch(metadata,ivec2(1,home-32),0).z>=texelFetch(metadata,ivec2(1,home),0).z-texelFetch(metadata,ivec2(1,home+32),0).z)return t;
float u=y-float(home),a0=float(texelFetch(metadata,ivec2(1,home),0).z);
float slope=(a0-float(texelFetch(metadata,ivec2(1,home-24),0).z))/24.0,strong=smoothstep(1.2,2.2,-slope*350.0/a0);
float end=slope*(bend==1?0.42:0.15),tail=bend==1?22.0:16.0,to=a0+end*u+(slope-end)*tail*(1.0-exp(-u/tail));
if(bend==3)to=a0/(1.0+u*(float(texelFetch(metadata,ivec2(1,home-12),0).z)-a0)/(12.0*a0));
vec2 centre=vec2(float(p.x)+column*float(p.z),float(p.y+(home-r.x)*p.z))/256.0;
return centre+(t-centre)*mix(1.0,to/a,strong);}
#endif
void main(){ivec2 pixel=ivec2(gl_FragCoord.xy);ivec2 p=ivec2((uvec2(pixel/sampling)*2u+1u)*uvec2(requested/sampling)/(uvec2(output_size/sampling)*2u));
p=p*sampling+pixel%sampling;ivec2 n=p/scale;uvec4 object=texelFetch(object_plane,n,0);ivec4 cfg=texelFetch(metadata,ivec2(0,n.y),0);
if(scale==1||cfg.x==1||object.a!=0u){rgb(texelFetch(native_plane,n,0).r);return;}
ivec4 a=texelFetch(metadata,ivec2(1,n.y),0),b=texelFetch(metadata,ivec2(2,n.y),0),c=texelFetch(metadata,ivec2(3,n.y),0);
int x=b.z+n.x;if(x<b.w||x>=c.x){rgb(0u);return;}int sx=p.x%scale,sy=p.y%scale;
ivec2 extra=texelFetch(metadata,ivec2(6,n.y),0).yz;bool sky=(texelFetch(metadata,ivec2(5,n.y),0).z&4)!=0;int part=sky?look.y:look.x&3,bend=sky?0:look.x>>2;
bool sprite=(object.r&255u)!=0u;if(look.z==1&&n.x+1>=extra.x&&n.x+1<=extra.y)object.rg=ob4(n*4+ivec2(sx,sy)*4/scale);
bool moved=false;vec2 to=vec2(0.0);
#ifdef HD_FIXED
  /* A Vanilla map with another ground: whole console dots, from their new place. */
if(part==0&&bend>0&&(cfg.x==3||cfg.x==4)){vec2 at=(vec2(a.xy)+float(x)*vec2(a.zw))/256.0;to=unbend(at,float(n.y),float(a.z),bend);moved=to!=at;}
#endif
if(!moved&&part==0&&(look.z==0||!(sprite||(object.r&255u)!=0u))){rgb(texelFetch(native_plane,n,0).r);return;}
int mx=part==0?0:sx,my=part==0?0:sy;
uint visible=object.b;uint index=0u;ivec3 art=ivec3(0);bool drawn=false;
if((visible&99u)!=0u){ivec2 t=ivec2(coord(a.x,a.z,b.x,x,mx,my),coord(a.y,a.w,b.y,x,mx,my));if(moved)t=ivec2(floor(to));float beam=-1.0;ivec2 along=ivec2(0,1);
#ifdef HD_AFFINE
#ifdef HD_FIXED
  /* Row p: base texel and Q20 fraction at the leftmost sample, then the step
   * between samples the same way. The fractions cannot overflow a uint. */
if(part!=0&&(cfg.x==3||cfg.x==4)){uvec4 o=texelFetch(affine_plane,ivec2(0,pixel.y),0),d=texelFetch(affine_plane,ivec2(1,pixel.y),0);
uint n=uint(p.x);t=ivec2(o.xy+n*d.xy+((o.zw+n*d.zw)>>20u));
if(part!=0&&bend>0){vec2 at=vec2(ivec2(o.xy+n*d.xy))+vec2(o.zw+n*d.zw)/1048576.0;
to=unbend(at,(float(p.y)+0.5)/float(scale)-0.5,(float(int(d.x))+float(d.z)/1048576.0)*float(scale)*256.0,bend);if(to!=at)t=ivec2(floor(to));}
if(sky&&look.w>0){vec2 rate=abs(vec2(ivec2(d.xy))+vec2(d.zw)/1048576.0);if(rate.y>rate.x)along=ivec2(1,0);
uvec2 part20=(o.zw+n*d.zw)&1048575u;beam=float(along.x!=0?part20.x:part20.y)/1048576.0;}}
#else
if(part!=0&&(cfg.x==3||cfg.x==4)){ivec4 map=texelFetch(metadata,ivec2(4,n.y),0);bvec2 uncertain=bvec2(true);
if((map.w&1)!=0){ivec4 lo=texelFetch(coordinate_plane,ivec2(n.x,pixel.y),0),hi=texelFetch(coordinate_plane,ivec2(n.x+1,pixel.y),0);
ivec2 frac=lo.zw&65535,delta=(hi.xy-lo.xy)*65536+(hi.zw&65535)-frac;
ivec2 numerator=frac*scale+sx*delta;int den=scale*65536;ivec2 q=ivec2(fd(numerator.x,den),fd(numerator.y,den));
ivec2 rem=numerator-q*den;t=lo.xy+q;uncertain=bvec2(rem.x<=2*scale||rem.x>=den-2*scale,rem.y<=2*scale||rem.y>=den-2*scale);
if((map.w&2)!=0)uncertain=bvec2(false);
if((lo.z&65536)!=0){t.x=lo.x;uncertain.x=false;}if((lo.w&65536)!=0){t.y=lo.y;uncertain.y=false;}}
#ifdef HD_FP64
if(any(uncertain)){uvec4 d0=texelFetch(affine_plane,ivec2(0,pixel.y),0),d1=texelFetch(affine_plane,ivec2(1,pixel.y),0);
precise double px=double(x)+double(sx)/double(scale);
precise double ox=packDouble2x32(d0.xy),oy=packDouble2x32(d0.zw);
precise double dx=packDouble2x32(d1.xy),dy=packDouble2x32(d1.zw);
precise double tx=(ox+px*dx)/256.0LF,ty=(oy+px*dy)/256.0LF;
if(uncertain.x)t.x=int(floor(canonical(tx)));if(uncertain.y)t.y=int(floor(canonical(ty)));}}
#else
if((map.w&1)==0){vec4 d=uintBitsToFloat(texelFetch(affine_plane,ivec2(0,pixel.y),0));
float px=float(x)+float(sx)/float(scale);t=ivec2(floor((d.xy+px*d.zw)/256.0));}}
#endif
#endif
#endif
index=fetch_index(t,cfg.z,cfg.y,texelFetch(metadata,ivec2(4,n.y),0),texelFetch(metadata,ivec2(5,n.y),0));
if(part==2&&art_layer==cfg.y&&index!=0u&&texelFetch(metadata,ivec2(4,n.y),0).x==0){art=art_at(t,cfg.z,sky?0:art_soft);drawn=true;}
  /* Blend the map's dots away from the viewer, never sideways: a tent of
   * look.w dots each way. The result is a change to this dot's colour, like art. */
if(beam>=0.0&&index!=0u){ivec4 m4=texelFetch(metadata,ivec2(4,n.y),0),m5=texelFetch(metadata,ivec2(5,n.y),0);vec3 sum=vec3(0.0);float total=0.0;
for(int k=-look.w;k<=look.w;++k){float w=float(look.w)-abs(float(k)+0.5-beam);if(w<=0.0)continue;ivec2 q=t+along*k;
uint i=fetch_index(q,cfg.z,cfg.y,m4,m5);if(i==0u)continue;uint z=color(0x5000u|i,object,n.y);
sum+=w*vec3(z&31u,(z>>5)&31u,(z>>10)&31u);total+=w;}
uint z=color(0x5000u|index,object,n.y);if(total>0.0){art=ivec3(floor((sum/total-vec3(z&31u,(z>>5)&31u,(z>>10)&31u))*(255.0/31.0)+0.5));drawn=true;}}}
uint bg=index!=0u?0x5000u|index:0x500u;uint mainp=(visible&1u)!=0u?bg:0x500u,sub=(visible&2u)!=0u?bg:0x500u;
if((texelFetch(metadata,ivec2(5,n.y),0).z&2)!=0&&(index&127u)!=0u){uint b2=((index&128u)!=0u?0x9100u:0x1100u)|(index&127u);
if((visible&32u)!=0u&&b2>mainp)mainp=b2;if((visible&64u)!=0u&&b2>sub)sub=b2;}
if((visible&4u)!=0u&&object.r>mainp)mainp=object.r;if((visible&8u)!=0u&&object.r>sub)sub=object.r;
bool inside=(visible&16u)!=0u;bool clip=cond((c.z>>6)&3,inside);
bool math=((mainp>>8)&15u)<6u&&!cond((c.z>>4)&3,inside)&&(uint(c.w)&(1u<<((mainp>>8)&15u)))!=0u;
uint v=color(mainp,object,n.y),other=uint(c.y);bool halve_color=math&&(c.w&64)!=0&&!clip;bool fixed_light=true;
if(math&&(c.z&2)!=0){if((sub&255u)!=0u){other=color(sub,object,n.y);fixed_light=false;}else halve_color=false;}
int l0=texelFetch(metadata,ivec2(5,n.y),0).w,l1=n.y+1<requested.y/scale?texelFetch(metadata,ivec2(5,n.y+1),0).w:0;
int k0=texelFetch(metadata,ivec2(6,n.y),0).x,k1=n.y+1<requested.y/scale?texelFetch(metadata,ivec2(6,n.y+1),0).x:0;
if((k1&0x40000000)==0)k1=k0;bool behind=mainp==0x500u&&(k0&0x20000000)!=0;
bool arted_sub=math&&!fixed_light&&drawn&&sub==(0x5000u|index);
if((l1&0x40000000)==0)l1=l0;bool faded=math&&fixed_light&&(l0&0x20000000)!=0;
uvec3 outc=uvec3(0);for(int channel=0;channel<3;++channel){int q=clip?0:int((v>>(5*channel))&31u);
if(math){int s=int((other>>(5*channel))&31u);q=max(0,q+((c.w&128)!=0?-s:s));if(halve_color)q/=2;q=min(q,31);}
bool arted=drawn&&mainp==(0x5000u|index);if(arted||faded||behind||arted_sub){
int f=clip?0:clamp((int((v>>(5*channel))&31u)*255+15)/31+(arted?art[channel]:0),0,255);
if(behind&&!clip){int e0=(k0>>(9*channel))&511,e1=(k1>>(9*channel))&511;f=(e0*(2*scale-2*sy-1)+e1*(2*sy+1)+2*scale)/(4*scale);}
if(math){int s=(int((other>>(5*channel))&31u)*255+15)/31;if(arted_sub)s=clamp(s+art[channel],0,255);
if(faded){int e0=(l0>>(9*channel))&511,e1=(l1>>(9*channel))&511;s=(e0*(2*scale-2*sy-1)+e1*(2*sy+1)+2*scale)/(4*scale);}f=max(0,f+((c.w&128)!=0?-s:s));if(halve_color)f/=2;f=min(f,255);}
outc[channel]=uint((2*f*cfg.w+15)/30);continue;}
int lv=brightness_truncate!=0?q*cfg.w/15:(2*q*cfg.w+15)/30;outc[channel]=uint((lv<<3)|(lv>>2));}
uint over=texelFetch(overlay_plane,n,0).r,alpha=over>>24;
uvec3 fg=uvec3((over>>16)&255u,(over>>8)&255u,over&255u);
outc=min(uvec3(255),(outc*(255u-alpha)+fg*255u+127u)/255u);
result=vec4(vec3(outc)/255.0,1.0);}
