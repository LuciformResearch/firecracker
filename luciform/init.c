/* L'init de l'image du bac à sable (LuciformResearch). Monte /work (le disque de l'espace, /dev/vdb, lecture-écriture) et
   /work/in (les entrées de l'exécution, /dev/vdc, lecture seule), joue /work/in/.run/commande sous bash dans un cgroup à
   lui, puis écrit dans /work/.run/ : stdout, stderr, code (« code durée_ms ») et arret (la borne qui l'a arrêté, ou rien).
   Les bornes dites : memoire (memory.max du cgroup, oom_kill), processus (pids.max), sortie (stdout ou stderr au-delà de
   SORTIE_MAX : le cgroup est tué), disque (après un job en échec, une écriture de 1 Mio sur le disque de l'espace rend ENOSPC). Le délai, lui, est
   tenu par l'hôte. Puis la VM redémarre : Firecracker s'arrête sur un redémarrage. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <time.h>
#include <sys/mount.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>

#define SORTIE_MAX (1 << 20)
#define PROCESSUS_MAX 64
#define CG "/sys/fs/cgroup/job"

static void fin(void) { sync(); reboot(RB_AUTOBOOT); }
static int ecrire(const char *f, const char *v) { int d = open(f, O_WRONLY); if (d < 0) return -1; int r = write(d, v, strlen(v)); close(d); return r; }
static long lire_cle(const char *f, const char *cle) {
  FILE *e = fopen(f, "r"); char k[64]; long v; long r = 0;
  if (!e) return 0;
  while (fscanf(e, "%63s %ld", k, &v) == 2) if (!strcmp(k, cle)) r = v;
  fclose(e); return r;
}
static long memoire_ko(void) {
  FILE *m = fopen("/proc/meminfo", "r"); char k[64]; long v = 0, r = 0; char u[8];
  if (!m) return 0;
  while (fscanf(m, "%63s %ld %7s", k, &v, u) == 3) if (!strcmp(k, "MemTotal:")) { r = v; break; }
  fclose(m); return r;
}
/* Le disque de l'espace est-il plein ? On y écrit 1 Mio : ext4 garde des blocs qu'aucune écriture ne prend, et un seuil
   de place libre se tromperait ; ENOSPC, lui, ne se trompe pas. */
static int disque_plein(void) {
  static char zero[1 << 20]; int d = open("/work/.run/sonde-disque", O_WRONLY | O_CREAT | O_TRUNC, 0600); int plein = 0;
  if (d < 0) return errno == ENOSPC;
  if (write(d, zero, sizeof zero) < 0 && errno == ENOSPC) plein = 1;
  if (fsync(d) < 0 && errno == ENOSPC) plein = 1;
  close(d); unlink("/work/.run/sonde-disque"); return plein;
}
int main(void) {
  mount("proc", "/proc", "proc", 0, 0); mount("sysfs", "/sys", "sysfs", 0, 0); mount("devtmpfs", "/dev", "devtmpfs", 0, 0);
  mount("tmpfs", "/tmp", "tmpfs", 0, "size=64m");
  if (mount("/dev/vdb", "/work", "ext4", 0, 0) != 0) { printf("INIT /work : %s\n", strerror(errno)); fin(); }
  mkdir("/work/in", 0755); mkdir("/work/.run", 0755); unlink("/work/.run/arret");
  int entrees = mount("/dev/vdc", "/work/in", "ext4", MS_RDONLY, 0) == 0;
  /* Le cgroup du job : la mémoire de l'invité moins 64 Mio pour l'init et le noyau, et 64 processus. */
  int cg = mount("cgroup2", "/sys/fs/cgroup", "cgroup2", 0, 0) == 0 && ecrire("/sys/fs/cgroup/cgroup.subtree_control", "+memory +pids") > 0
           && mkdir(CG, 0755) == 0;
  if (cg) {
    char v[32]; long ko = memoire_ko() - 64 * 1024; if (ko < 64 * 1024) ko = 64 * 1024;
    snprintf(v, sizeof v, "%ld", ko * 1024); ecrire(CG "/memory.max", v); ecrire(CG "/memory.swap.max", "0");
    snprintf(v, sizeof v, "%d", PROCESSUS_MAX); ecrire(CG "/pids.max", v);
  }
  /* Le verdict s'écrit dans des fichiers dont la place est prise avant le job : sur un disque que le job a rempli, un
     fichier neuf ne trouverait plus de bloc, et la borne du disque ne se dirait jamais. */
  static char reserve[4096];
  int fc = open("/work/.run/code", O_RDWR | O_CREAT | O_TRUNC, 0644), fa = open("/work/.run/arret", O_RDWR | O_CREAT | O_TRUNC, 0644);
  if (fc >= 0) { write(fc, reserve, sizeof reserve); fsync(fc); }
  if (fa >= 0) { write(fa, reserve, sizeof reserve); fsync(fa); }
  int so[2], se[2]; pipe(so); pipe(se);
  struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
  pid_t p = fork();
  if (p == 0) {
    if (cg) { char v[16]; snprintf(v, sizeof v, "%d", getpid()); ecrire(CG "/cgroup.procs", v); }
    int i = open(entrees ? "/work/in/.run/stdin" : "/dev/null", O_RDONLY); if (i < 0) i = open("/dev/null", O_RDONLY);
    dup2(i, 0); dup2(so[1], 1); dup2(se[1], 2); close(so[0]); close(se[0]); close(so[1]); close(se[1]);
    setenv("PATH", "/usr/bin:/bin", 1); setenv("HOME", "/work", 1); setenv("MPLBACKEND", "Agg", 1); setenv("LANG", "C.UTF-8", 1);
    chdir("/work"); execl("/usr/bin/bash", "bash", "/work/in/.run/commande", (char *)0); _exit(127);
  }
  close(so[1]); close(se[1]);
  int fo = open("/work/.run/stdout", O_WRONLY | O_CREAT | O_TRUNC, 0644), fe = open("/work/.run/stderr", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  long n_o = 0, n_e = 0; int sortie = 0; char buf[65536];
  struct pollfd t[2] = { { so[0], POLLIN, 0 }, { se[0], POLLIN, 0 } }; int ouverts = 2;
  /* Copier la sortie et l'erreur jusqu'à leur borne ; au-delà, tuer le cgroup du job : c'est la borne qui l'arrête. */
  while (ouverts > 0) {
    if (poll(t, 2, -1) < 0) { if (errno == EINTR) continue; break; }
    for (int k = 0; k < 2; k++) {
      if (t[k].fd < 0 || !(t[k].revents & (POLLIN | POLLHUP))) continue;
      ssize_t r = read(t[k].fd, buf, sizeof buf);
      if (r <= 0) { close(t[k].fd); t[k].fd = -1; ouverts--; continue; }
      long *n = k == 0 ? &n_o : &n_e; int f = k == 0 ? fo : fe;
      long garde = SORTIE_MAX - *n; if (garde > 0) write(f, buf, r < garde ? r : garde);
      *n += r;
      if (*n > SORTIE_MAX && !sortie) { sortie = 1; if (cg) ecrire(CG "/cgroup.kill", "1"); else kill(p, SIGKILL); }
    }
  }
  int s = 0; waitpid(p, &s, 0); clock_gettime(CLOCK_MONOTONIC, &b); close(fo); close(fe);
  int code = WIFEXITED(s) ? WEXITSTATUS(s) : 128 + WTERMSIG(s);
  const char *arret = "";
  if (sortie) arret = "sortie";
  else if (cg && lire_cle(CG "/memory.events", "oom_kill") > 0) arret = "memoire";
  else if (cg && lire_cle(CG "/pids.events", "max") > 0) arret = "processus";
  else if (code != 0 && disque_plein()) arret = "disque";
  char ligne[64];
  int n = snprintf(ligne, sizeof ligne, "%d %ld\n", code, (b.tv_sec - a.tv_sec) * 1000 + (b.tv_nsec - a.tv_nsec) / 1000000);
  if (fc >= 0) { pwrite(fc, ligne, n, 0); ftruncate(fc, n); close(fc); }
  if (fa >= 0) { pwrite(fa, arret, strlen(arret), 0); ftruncate(fa, strlen(arret)); close(fa); }
  fin(); return 0;
}
