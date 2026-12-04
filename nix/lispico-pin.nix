let
  commit = "1c580f1f29288da00156f5804b0d19a083f344c0";
  hash = "sha256:0ikb0r2ap331dxxx854kpm3sc6ynckf2yyfk8bc78rwkdscwbh0b";
in
builtins.fetchTarball {
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  sha256 = hash;
}
