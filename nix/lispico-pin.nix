rec {
  commit = "7b3aa0e138fa834805709ee43ad2fd2c4c72b697";
  hash = "sha256:1qy9f8i9c088chrg8v2yw9xhixwc13y6mwgrvkglmjnvm8c4xd9p";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
