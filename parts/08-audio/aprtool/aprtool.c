typedef unsigned u; typedef unsigned char b;
static long sc(long n,long a,long c,long d,long e){register long r7 __asm__("r7")=n,r0 __asm__("r0")=a,r1 __asm__("r1")=c,r2 __asm__("r2")=d,r3 __asm__("r3")=e;__asm__ volatile("svc 0":"+r"(r0):"r"(r7),"r"(r1),"r"(r2),"r"(r3):"memory");return r0;}
static void p(const char*s){u n=0;while(s[n])n++;sc(4,1,(long)s,n,0);}
static void hx(u v){char s[10];int i;for(i=0;i<8;i++){int d=v>>(28-4*i)&15;s[i]=d<10?'0'+d:'a'+d-10;}s[8]=' ';s[9]=0;p(s);}
struct pf{int fd;short ev,rev;};
static u buf[256];
static void ask(int fd,const char*name,u svc,u op,u tok){
  u m[5];b*h=(b*)m;long r;int k;
  h[0]=0x50;h[1]=2;h[2]=20;h[3]=0;h[4]=svc;h[5]=5;h[6]=0;h[7]=0;h[8]=svc;h[9]=4;h[10]=0;h[11]=0;m[3]=tok;m[4]=op;
  p(name);p(" op=");hx(op);r=sc(4,fd,(long)m,20,0);p("write=");hx(r);p("\n");
  for(k=0;k<4;k++){struct pf f={fd,1,0};r=sc(168,(long)&f,1,700,0);if(r<=0)break;r=sc(3,fd,(long)buf,sizeof buf,0);p("  got ");hx(r);if(r<=0){p("\n");break;}for(u i=0;i<(u)r/4&&i<40;i++)hx(buf[i]);p("\n");}
}
void cmain(long*sp){char*path=sp[0]>1?(char*)sp[2]:"/dev/rpmsg0";int fd=sc(5,(long)path,2,0,0);p("open ");hx(fd);p("\n");if(fd>=0){
 ask(fd,"core GET_STATE",3,0x1290c,1);ask(fd,"core GET_VERSIONS",3,0x12905,2);ask(fd,"core GET_VERSION_OLD",3,0x11270,3);ask(fd,"core GET_FWK",3,0x1292c,4);}
 sc(1,0,0,0,0);}
__asm__(".globl _start\n_start: mov r0,sp\n bl cmain\n");
