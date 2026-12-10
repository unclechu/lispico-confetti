rec {
  commit = "662558a854781ff28820b24724767cf665dafea6";
  hash = "sha256:105qp04rzdb8vxi2iab2vx7629yxcp0jzj157b7wq3vfvwxva2kl";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
