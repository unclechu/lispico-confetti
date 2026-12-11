rec {
  commit = "15a3f44a4a4c22085ab8dae4d1fdfd1111f89479";
  hash = "sha256:0gp56b28clk1vp6ign29i4q0pa9yx3205y9hapvpm9lcanfwrvif";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
