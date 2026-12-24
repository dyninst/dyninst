/*
 * far_plt_call rewrites this program so that work() calls the library's
 * far_plt_call_exit(42) on entry.  Unrewritten, it exits with 1.
 */

int far_plt_call_status(void);

__attribute__((noinline)) int work(void)
{
  return far_plt_call_status();
}

int main(void)
{
  return work();
}
