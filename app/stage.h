/* AFTERDARK, embedded stage. Coordinates in turns and camera space. */
static float wrap01(float u){return u-fm_floorf(u);}
static float sn(float u){return fm_sin_turns(u);}
static float cs(float u){return sn(u+.25f);}
static float seed01(int i){
    uint32_t x=(uint32_t)i*2654435761u;
    x^=x>>16;x*=2246822519u;x^=x>>13;x*=3266489917u;x^=x>>16;
    return (x>>8)/16777216.f;
}
void dark_stage(int mode,float t,const float *lv,int detail){
    float v[6];
    for(int i=0;i<6;i++)v[i]=fm_clampf(lv[i]*1.7f,0,1);
    if(mode==5){t*=.46f;mode=(int)(t/6)%5;}
    float cx=120+12*sn(t*.065f)+8*v[2],cy=114+7*cs(t*.08f);
    float pulse=1+.12f*v[0]+.16f*v[1];
    vg_fill(0,0,240,240,0);
    sc_nebula(t*.46f,3+4*v[3],R_VIO,R_MAG);
    for(int i=1;i<=110+detail*95;i++){
        float z=.24f+wrap01(seed01(i)-t*.053f);
        int x=120+(seed01(i+600)-.5f)*240/z,y=120+(seed01(i+950)-.5f)*240/z;
        vg_dot(x,y,COL(R_ICE,6+(int)(10*seed01(i+9)+8*v[5])));
    }
    if(mode==0){
        /* Three tilted streams, obscured on the far side of the horizon. */
        float tilt=.2f+.14f*sn(t*.06f),r=(29+6*sn(t*.12f))*pulse;
        for(int pass=0;pass<2;pass++){
            if(pass){
                for(int y=-(int)r;y<=(int)r;y++){
                    int w=(int)fm_sqrtf(r*r-y*y);
                    vg_fill((int)cx-w,(int)cy+y,2*w+1,1,0);
                }
                for(int j=0;j<400;j++){
                    float u=j/400.f;
                    vg_dot(cx+r*cs(u),cy+r*sn(u),COL(R_ORG,24));
                }
            }
            for(int i=0;i<1800+detail*1600;i++){
                float q=seed01(i),u=seed01(i+4000)+t*(.22f-.15f*q);
                float z=sn(u);if((z>0)!=pass)continue;
                float d=(r+4+85*q*q)*190/(190+z*35);
                float x=d*cs(u),y=d*tilt*z+3*sn(3*u+q+t*.12f);
                if(!pass)y-=r*.94f*fm_expf(-x*x/(1.45f*r*r));
                vg_dot(cx+x,cy+y-x*.23f,COL(q<.55f?R_ORG:R_MAG,10+(int)(12*(1-q)+6*v[4])));
            }
        }
    }else if(mode==1){
        /* Project depth shells as the camera travels down the belt. */
        for(int i=42+detail*18;i>=0;i--){
            float z=.55f+6*wrap01((i+.5f)/(43+detail*18)-t*.095f);
            float a=seed01(i)*7+t*.026f,d=130+215*seed01(i+61);
            float x=cx+d*cs(a)/z,y=cy+d*sn(a)/z;
            float r=(15+36*seed01(i+85))*pulse/z;
            if(x>-r&&x<240+r&&y>-r&&y<240+r)
                sc_solid(i%3,t*.12f+a,t*.06f+i*.17f,x,y,r,i%2?R_VIO:R_CYAN,.09f*v[2],.48f+.4f*v[3]);
        }
    }else if(mode==3){
        float h=102-9*v[1],shift=20*sn(t*.09f);
        for(int i=-12;i<=12;i++)vg_line(cx,h,120+shift+i*49,240,COL(R_CYAN,16));
        for(int i=0;i<24;i++){
            float w=1/(1+wrap01(i/24.f-t*.23f)*24);
            vg_line(0,h+140*w,239,h+140*w,COL(R_VIO,18));
        }
        for(int i=11;i>=0;i--){
            float z=1+12*wrap01(i/12.f-t*.14f),w=144/z;
            float x=cx+shift/z,top=h-w*pulse,bot=h+.94f*w;
            int col=COL(i%2?R_MAG:R_CYAN,12+(int)(14*v[2]));
            vg_line(x-w,bot,x-w,top,col);vg_line(x-w,top,x+w,top,col);vg_line(x+w,top,x+w,bot,col);
        }
        sc_solid(0,t*.14f,t*.09f,cx,h,17*pulse,R_ORG,v[0]*.4f,.9f);
    }else{
        /* Rotating volumetric filaments projected at varying depths. */
        int count=mode==4?2800+detail*1800:700+detail*400;
        for(int i=0;i<count;i++){
            float q=seed01(i),a=q*1.55f+(i%3)/3.f+t*.042f;
            float r=(12+q*117)*pulse,tilt=.12f*sn(t*.031f)+.11f;
            float z=r*sn(a),s=230/(240+z*sn(tilt));
            float noise=(seed01(i+9000)-.5f)*(15+24*v[5]);
            float x=r*cs(a)+noise,y=z*cs(tilt)+18*sn(4*a+t*.1f)+noise;
            vg_dot(cx+x*s,cy+y*s,COL(i%3==0?R_CYAN:i%3==1?R_MAG:R_VIO,5+(int)(9*v[3]+6*q)));
        }
    }
    for(int i=0;i<(mode==2?24:4);i++){
        float u=wrap01(t*(.19f+.42f*seed01(i))+seed01(700+i));
        float x=320-420*u,y=220*seed01(900+i)+155*u-75,d=(10+36*v[4]+12*v[0])*(1-u);
        for(int j=0;j<5;j++)vg_line(x+d*j*.2f,y-d*j*.078f,x+d*(j+1)*.2f,y-d*(j+1)*.078f,COL(R_ICE,26-j*5));
        vg_dot(x,y,31);
    }
}

