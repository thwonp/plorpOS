/* drive SOCK SPEC: one game a line: name|secs|core|rom|save|k=v,k=v|state. secs P900 = until a making core says PACKS. */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <poll.h>
#include <time.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
static int fd=-1; static char rb[8192]; static size_t ru;
static double now(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec+t.tv_nsec/1e9;}
static double T0;
static int conn(const char*p){struct sockaddr_un a={AF_UNIX,""};snprintf(a.sun_path,sizeof a.sun_path,"%s",p);ru=0;
 for(int i=0;i<100;i++){fd=socket(AF_UNIX,SOCK_STREAM,0);if(!connect(fd,(void*)&a,sizeof a))return 1;close(fd);usleep(100000);}return 0;}
/* wait for a line starting with want (NULL: none) up to s seconds; 1 found, 0 timeout, -1 gone */
static int wait_for(const char*want,double s,int show){double end=now()+s;for(;;){char*nl;
 while((nl=memchr(rb,'\n',ru))){size_t l=nl-rb+1;char line[400];size_t c=l<sizeof line?l-1:sizeof line-1;memcpy(line,rb,c);line[c]=0;memmove(rb,nl+1,ru-l);ru-=l;
  if(show&&strncmp(line,"LEVEL",5)&&strncmp(line,"SPEED",5)&&strncmp(line,"OPTION",6))printf("  %7.2f <- %.160s\n",now()-T0,line);
  if(want&&!strncmp(line,want,strlen(want)))return 1;}
 double left=end-now();if(left<=0)return 0;struct pollfd p={fd,POLLIN,0};if(poll(&p,1,(int)(left*1000)+1)<=0)return 0;
 if(ru>=sizeof rb-1)ru=0;ssize_t n=read(fd,rb+ru,sizeof rb-ru);if(n<=0)return -1;ru+=n;}}
static void snd(const char*f,...){char b[3000];va_list a;__builtin_va_start(a,f);int n=vsnprintf(b,sizeof b-2,f,a);__builtin_va_end(a);b[n++]='\n';if(write(fd,b,n)<0)perror("write");}
static int packs(void){char p[300],l[500];snprintf(p,sizeof p,"%s/diatom.log",getenv("OUT"));FILE*f=fopen(p,"r");int n=0;if(!f)return 0;while(fgets(l,500,f))n+=!strncmp(l,"PACKS ",6);fclose(f);return n;}
static void mem(const char*w){FILE*f=fopen("/proc/meminfo","r");char l[200];long a=0;while(fgets(l,200,f))sscanf(l,"MemAvailable: %ld",&a);fclose(f);
 long rss=0;f=popen("for p in $(pidof diatom); do grep RssAnon /proc/$p/status; done","r");while(fgets(l,200,f)){long r=0;sscanf(l,"RssAnon: %ld",&r);rss+=r;}pclose(f);
 long slab=0,cma=0;f=fopen("/proc/meminfo","r");while(fgets(l,200,f)){sscanf(l,"Slab: %ld",&slab);sscanf(l,"CmaFree: %ld",&cma);}fclose(f);
 printf("  MEM %s: available %ld kB, diatom anon %ld kB, slab %ld kB, cmafree %ld kB\n",w,a,rss,slab,cma);}
int main(int c,char**v){setvbuf(stdout,0,_IOLBF,0);T0=now();FILE*s=fopen(v[2],"r");char l[3000];mem("start");int bad=0,k=0;
 while(fgets(l,sizeof l,s)){l[strcspn(l,"\n")]=0;if(!*l||*l=='#')continue;char*f[8]={0};char*p=l;for(int i=0;i<8&&p;i++)f[i]=strsep(&p,"|");
  k++;printf("== %d %s (%s s) %s\n",k,f[0],f[1],f[5]?f[5]:"");
  if(!conn(v[1])){puts("  NO SOCKET");return 2;}wait_for("READY",5,0);
  snd("SETMUTE\ton=1");
  if(f[5]){char*o=f[5],*q;while((q=strsep(&o,","))){char*e=strchr(q,'=');if(!e)continue;*e=0;snd("SETOPT\tkey=%s\tvalue=%s",q,e+1);}}
  double t=now();snd("RUN\tcore=%s\trom=%s\tsave=%s\tmode=aspect\tresume=%s\texit_state=%s/%s.state\texit_preview=%s/%s.bmp",f[2],f[3],f[4],f[6]?f[6]:"",getenv("OUT"),f[0],getenv("OUT"),f[0]);int p0=packs();
  int r=wait_for("RUNNING",120,1);if(r!=1){printf("  FAIL no RUNNING (%d)\n",r);bad++;close(fd);sleep(2);continue;}
  printf("  RUNNING after %.0f ms\n",(now()-t)*1000);
  double secs=atof(f[1]);if(*f[1]=='P'){secs=atof(f[1]+1);double e=now()+secs;r=0;while(now()<e&&packs()==p0&&!(r=wait_for("EXIT",3,1)));printf("  %7.2f packs %d\n",now()-t,packs()-p0);}else r=wait_for("EXIT",secs,1);if(r){printf("  FAIL ended early (%d)\n",r);bad++;close(fd);sleep(2);continue;}
  if(*f[1]!='P'){snd("SAVE\tpath=%s/%s.state\tpreview=%s/%s.bmp",getenv("OUT"),f[0],getenv("OUT"),f[0]);wait_for("SAVED",10,1);}
  mem("in game");snd("STOP");r=wait_for("EXIT",15,1);if(r!=1){printf("  FAIL no EXIT (%d)\n",r);bad++;}
  wait_for("zzz",3,0);close(fd);sleep(1);mem("after");}
 printf("DONE bad=%d of %d\n",bad,k);return bad;}
