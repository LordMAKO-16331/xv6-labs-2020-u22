#include "kernel/types.h"
#include "user/user.h"
#include "kernel/param.h"

#define MAXLINE 512

int
main(int argc, char *argv[])
{
  char buf[MAXLINE];
  char *xargv[MAXARG];
  int i;
  int n = 0;
  char c;

  if(argc < 2){
    fprintf(2, "usage: xargs command [args...]\n");
    exit(1);
  }

  for(i = 1; i < argc; i++){
    xargv[i - 1] = argv[i];
  }

  while(read(0, &c, 1) == 1){
    if(c == '\n'){
      buf[n] = 0;

      xargv[argc - 1] = buf;
      xargv[argc] = 0;

      if(fork() == 0){
        exec(xargv[0], xargv);
        fprintf(2, "xargs: exec failed\n");
        exit(1);
      }

      wait(0);
      n = 0;
    } else {
      if(n < MAXLINE - 1){
        buf[n++] = c;
      }
    }
  }

  if(n > 0){
    buf[n] = 0;

    xargv[argc - 1] = buf;
    xargv[argc] = 0;

    if(fork() == 0){
      exec(xargv[0], xargv);
      fprintf(2, "xargs: exec failed\n");
      exit(1);
    }

    wait(0);
  }

  exit(0);
}
