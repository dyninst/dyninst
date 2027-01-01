/*
 * hidden is static and only its address is stored, in data. Once the library
 * is stripped no symbol names it and no call reaches it: its FDE in .eh_frame
 * is the only sign that a function starts there.
 */
static int hidden(int x) {
  int sum = 0;
  for (int i = 0; i < x; ++i) {
    sum += i * x;
  }
  return sum;
}

int (*const fde_hint_table[])(int) = {hidden};
