/* L'init de l'image du bac à sable (LuciformResearch). Monte /work (le disque de l'espace, /dev/vdb, lecture-écriture) et
   /work/in (les entrées de l'exécution, /dev/vdc, lecture seule), joue /work/in/.run/commande sous bash, écrit sa sortie,
   son erreur, son code et sa durée dans /work/.run/, puis redémarre la VM : Firecracker s'arrête sur un redémarrage. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/wait.h>
static void fin(void) { sync(); reboot(RB_AUTOBOOT); }
int main(void) {
  mount("proc", "/proc", "proc", 0, 0); mount("sysfs", "/sys", "sysfs", 0, 0); mount("devtmpfs", "/dev", "devtmpfs", 0, 0);
  mount("tmpfs", "/tmp", "tmpfs", 0, "size=64m");
  if (mount("/dev/vdb", "/work", "ext4", 0, 0) != 0) { printf("INIT /work : %s\n", strerror(errno)); fin(); }
  mkdir("/work/in", 0755); mkdir("/work/.run", 0755);
  int entrees = mount("/dev/vdc", "/work/in", "ext4", MS_RDONLY, 0) == 0;
  struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
  pid_t p = fork();
  if (p == 0) {
    int o = open("/work/.run/stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644), e = open("/work/.run/stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int i = open(entrees ? "/work/in/.run/stdin" : "/dev/null", O_RDONLY); if (i < 0) i = open("/dev/null", O_RDONLY);
    dup2(i, 0); dup2(o, 1); dup2(e, 2);
    setenv("PATH", "/usr/bin:/bin", 1); setenv("HOME", "/work", 1); setenv("MPLBACKEND", "Agg", 1); setenv("LANG", "C.UTF-8", 1);
    chdir("/work"); execl("/usr/bin/bash", "bash", "/work/in/.run/commande", (char *)0); _exit(127);
  }
  int s = 0; waitpid(p, &s, 0); clock_gettime(CLOCK_MONOTONIC, &b);
  FILE *c = fopen("/work/.run/code", "w");
  if (c) { fprintf(c, "%d %ld\n", WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s), (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000); fclose(c); }
  fin(); return 0;
}
