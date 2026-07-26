#include "kernel/types.h"
#include "user/user.h"

void
sieve(int left_pipe[2])
{
  int prime;
  int num;

  close(left_pipe[1]);

  if(read(left_pipe[0], &prime, sizeof(prime)) == 0){
    close(left_pipe[0]);
    exit(0);
  }

  printf("prime %d\n", prime);

  int right_pipe[2];
  pipe(right_pipe);

  int pid = fork();

  if(pid < 0){
    fprintf(2, "fork failed\n");
    exit(1);
  }

  if(pid == 0){
    close(left_pipe[0]);
    sieve(right_pipe);
    exit(0);
  } else {
    close(right_pipe[0]);

    while(read(left_pipe[0], &num, sizeof(num)) != 0){
      if(num % prime != 0){
        write(right_pipe[1], &num, sizeof(num));
      }
    }

    close(left_pipe[0]);
    close(right_pipe[1]);
    wait(0);
    exit(0);
  }
}

int
main(int argc, char *argv[])
{
  int p[2];

  pipe(p);

  int pid = fork();

  if(pid < 0){
    fprintf(2, "fork failed\n");
    exit(1);
  }

  if(pid == 0){
    sieve(p);
    exit(0);
  } else {
    close(p[0]);

    for(int i = 2; i <= 35; i++){
      write(p[1], &i, sizeof(i));
    }

    close(p[1]);
    wait(0);
    exit(0);
  }
}
