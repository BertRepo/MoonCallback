use mooncallback::{PostError, Queue};

fn main() {
    assert!(Queue::new(0, 3, 3).is_none());
    let mut queue = Queue::new(1, 3, 3).unwrap();
    let tx = queue.sender();
    std::thread::spawn(move || {
        assert_eq!(tx.post(1, 2, b"long"), Err(PostError::Oversize));
        tx.post(1, 2, b"a\0b").unwrap();
        assert_eq!(tx.post(1, 2, &[]), Err(PostError::Full));
    })
    .join()
    .unwrap();
    let event = queue.pop().unwrap();
    assert_eq!((event.id(), event.generation()), (1, 2));
    let late = queue.sender();
    late.post(1, 3, &[]).unwrap();
    queue.close();
    assert!(queue.pop().unwrap().data().is_empty());
    assert!(queue.pop().is_none());
    drop(queue);
    assert_eq!(late.post(1, 3, &[]), Err(PostError::Closed));
    drop(late);
    assert_eq!(event.data(), b"a\0b");
}
