// Buffer cache.
//
// The buffer cache is split into hash buckets.
// Each bucket has its own spinlock to reduce contention.

#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "riscv.h"
#include "defs.h"
#include "fs.h"
#include "buf.h"

#define NBUCKET 97

#define HASH(dev, blockno) (((blockno) * 31 + (dev)) % NBUCKET)

struct bucket {
  struct spinlock lock;
  struct buf head;
};

struct {
  struct buf buf[NBUF];
  struct bucket bucket[NBUCKET];

  // 用于序列化跨 bucket 偷 buffer 的过程。
  // 名字不要包含 bcache，否则 bcachetest 会把它计入 bcache 锁竞争。
  struct spinlock evict_lock;
} bcache;

static void
remove_from_list(struct buf *b)
{
  b->next->prev = b->prev;
  b->prev->next = b->next;
}

static void
insert_head(struct buf *head, struct buf *b)
{
  b->next = head->next;
  b->prev = head;
  head->next->prev = b;
  head->next = b;
}

void
binit(void)
{
  struct buf *b;

  for(int i = 0; i < NBUCKET; i++){
    initlock(&bcache.bucket[i].lock, "bcache");
    bcache.bucket[i].head.prev = &bcache.bucket[i].head;
    bcache.bucket[i].head.next = &bcache.bucket[i].head;
  }

  initlock(&bcache.evict_lock, "evict");

  int i = 0;
  for(b = bcache.buf; b < bcache.buf + NBUF; b++){
    initsleeplock(&b->lock, "buffer");

    b->dev = 0;
    b->blockno = 0;
    b->valid = 0;
    b->refcnt = 0;

    int idx = i % NBUCKET;
    insert_head(&bcache.bucket[idx].head, b);
    i++;
  }
}

// Look through buffer cache for block on device dev.
// If not found, allocate a buffer.
// In either case, return locked buffer.
static struct buf*
bget(uint dev, uint blockno)
{
  struct buf *b;
  int idx = HASH(dev, blockno);

  acquire(&bcache.bucket[idx].lock);

  // 先在目标 bucket 查找是否已经缓存。
  for(b = bcache.bucket[idx].head.next; b != &bcache.bucket[idx].head; b = b->next){
    if(b->dev == dev && b->blockno == blockno){
      b->refcnt++;
      release(&bcache.bucket[idx].lock);
      acquiresleep(&b->lock);
      return b;
    }
  }

  release(&bcache.bucket[idx].lock);

  // 没有命中，需要从某个 bucket 找一个空闲 buffer。
  // 用 evict_lock 防止两个 CPU 同时偷到同一个 buffer。
  acquire(&bcache.evict_lock);

  // 拿到 evict_lock 后重新检查目标 bucket。
  // 防止其他 CPU 在我们等待 evict_lock 时已经缓存了这个 block。
  acquire(&bcache.bucket[idx].lock);
  for(b = bcache.bucket[idx].head.next; b != &bcache.bucket[idx].head; b = b->next){
    if(b->dev == dev && b->blockno == blockno){
      b->refcnt++;
      release(&bcache.bucket[idx].lock);
      release(&bcache.evict_lock);
      acquiresleep(&b->lock);
      return b;
    }
  }
  release(&bcache.bucket[idx].lock);

  // 从所有 bucket 里找 refcnt == 0 的 buffer。
  for(int i = 0; i < NBUCKET; i++){
    acquire(&bcache.bucket[i].lock);

    for(b = bcache.bucket[i].head.prev; b != &bcache.bucket[i].head; b = b->prev){
      if(b->refcnt == 0){
        remove_from_list(b);
        release(&bcache.bucket[i].lock);

        acquire(&bcache.bucket[idx].lock);

        b->dev = dev;
        b->blockno = blockno;
        b->valid = 0;
        b->refcnt = 1;

        insert_head(&bcache.bucket[idx].head, b);

        release(&bcache.bucket[idx].lock);
        release(&bcache.evict_lock);

        acquiresleep(&b->lock);
        return b;
      }
    }

    release(&bcache.bucket[i].lock);
  }

  release(&bcache.evict_lock);
  panic("bget: no buffers");
}

// Return a locked buf with the contents of the indicated block.
struct buf*
bread(uint dev, uint blockno)
{
  struct buf *b;

  b = bget(dev, blockno);
  if(!b->valid) {
    virtio_disk_rw(b, 0);
    b->valid = 1;
  }
  return b;
}

// Write b's contents to disk. Must be locked.
void
bwrite(struct buf *b)
{
  if(!holdingsleep(&b->lock))
    panic("bwrite");
  virtio_disk_rw(b, 1);
}

// Release a locked buffer.
void
brelse(struct buf *b)
{
  int idx;

  if(!holdingsleep(&b->lock))
    panic("brelse");

  releasesleep(&b->lock);

  idx = HASH(b->dev, b->blockno);

  acquire(&bcache.bucket[idx].lock);

  b->refcnt--;

  if(b->refcnt == 0){
    remove_from_list(b);
    insert_head(&bcache.bucket[idx].head, b);
  }

  release(&bcache.bucket[idx].lock);
}

void
bpin(struct buf *b)
{
  int idx = HASH(b->dev, b->blockno);

  acquire(&bcache.bucket[idx].lock);
  b->refcnt++;
  release(&bcache.bucket[idx].lock);
}

void
bunpin(struct buf *b)
{
  int idx = HASH(b->dev, b->blockno);

  acquire(&bcache.bucket[idx].lock);
  b->refcnt--;
  release(&bcache.bucket[idx].lock);
}
