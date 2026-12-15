/* AFE port test over /dev/rpmsgN: afe PATH start | stop | tone GAIN_Q13 MS */
typedef unsigned u; typedef unsigned char b; typedef unsigned short h;
static long sc(long n,long a,long c,long d,long e){register long r7 __asm__("r7")=n,r0 __asm__("r0")=a,r1 __asm__("r1")=c,r2 __asm__("r2")=d,r3 __asm__("r3")=e;__asm__ volatile("svc 0":"+r"(r0):"r"(r7),"r"(r1),"r"(r2),"r"(r3):"memory");return r0;}
static void p(const char*s){u n=0;while(s[n])n++;sc(4,1,(long)s,n,0);}
static void hx(u v){char s[10];int i;for(i=0;i<8;i++){int d=v>>(28-4*i)&15;s[i]=d<10?'0'+d:'a'+d-10;}s[8]=' ';s[9]=0;p(s);}
static u num(const char*s){u v=0;while(*s>='0'&&*s<='9')v=v*10+*s++-'0';return v;}
struct pf{int fd;short ev,rev;};
static u buf[256],m[64];
static int ask(int fd,const char*name,u op,u n){ /* n = payload words at m+5 */
  long r;int k;u len=20+n*4;
  m[0]=0x0250|len<<16;m[1]=0x0504|0;m[2]=0x0404;
  m[1]=(u)4|5u<<8;m[2]=(u)4|4u<<8;m[3]=op;m[4]=op;
  p(name);r=sc(4,fd,(long)m,len,0);if(r!=(long)len){p(" write ");hx(r);}
  for(k=0;k<6;k++){struct pf f={fd,1,0};r=sc(168,(long)&f,1,1500,0);if(r<=0){p(" NO ANSWER\n");return -1;}
    r=sc(3,fd,(long)buf,sizeof buf,0);if(r<20){p(" read ");hx(r);p("\n");return -1;}
    p(" -> ");for(u i=4;i<(u)r/4&&i<14;i++)hx(buf[i]);
    if(buf[3]==op||buf[5]==op){p("\n");return buf[6];}}
  return -1;}
#define PORT 0x4000
void cmain(long*sp){int ac=sp[0];char**av=(char**)(sp+1);if(ac<3)sc(1,2,0,0,0);
 int fd=sc(5,(long)av[1],2,0,0);if(fd<0){p("open ");hx(fd);p("\n");sc(1,1,0,0,0);}
 if(av[2][0]=='s'&&av[2][3]=='r'){ }
 if(av[2][2]=='a'){ /* start */
  m[5]=PORT|(12+24)<<16;m[6]=0;m[7]=0;m[8]=0;m[9]=0x1020c;m[10]=0x10212;m[11]=24;
  m[12]=1;m[13]=0|16<<16;m[14]=0|1<<16;m[15]=144;m[16]=0;m[17]=48000;
  ask(fd,"AFE config",0x100EF,13);m[5]=PORT;ask(fd,"AFE start",0x100E5,1);
 }else if(av[2][0]=='s'){m[5]=PORT;ask(fd,"AFE stop",0x100E6,1);
 }else if(av[2][0]=='t'&&ac>4){u g=num(av[3]),ms=num(av[4]);if(g>0x1000)g=0x1000;if(ms>3000)ms=3000;
  m[5]=ms;m[6]=0;m[7]=600|600<<16;m[8]=g|1<<16;m[9]=PORT;ask(fd,"tone",0x10102,5);}
 else if(av[2][0]=='t'){m[5]=m[6]=0;m[7]=600|600<<16;m[8]=0|1<<16;m[9]=PORT;ask(fd,"tone off",0x10102,5);}
 sc(1,0,0,0,0);}
__asm__(".globl _start\n_start: mov r0,sp\n bl cmain\n");
