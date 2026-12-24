# what there is of a copy that was stopped stays there
# fails: 4
PAIRS = [('            except BaseException:\n                os.unlink(name, dir_fd=parent)\n                raise\n',
          '            except BaseException:\n                raise\n')]
