use rune_markdown::{Event, Parser, Tag, TagEnd};
use std::ffi::c_void;

#[unsafe(no_mangle)]
pub unsafe extern "C" fn outline(
    utf8: *const u8,
    length: usize,
    context: *mut c_void,
    visit: extern "C" fn(*mut c_void, usize, *const u8, usize),
) -> usize {
    let Ok(source) = std::str::from_utf8(unsafe { std::slice::from_raw_parts(utf8, length) }) else {
        return 0;
    };
    let mut words = 0;
    let mut heading = None;
    let mut label = String::new();
    let mut position = 0;
    let mut offset = 0;
    for (event, range) in Parser::new(source).into_offset_iter() {
        match event {
            Event::Start(Tag::Heading { .. }) => {
                position += source[offset..range.start].encode_utf16().count();
                offset = range.start;
                heading = Some(position);
                label.clear();
            }
            Event::Text(text) | Event::Code(text) => {
                words += text.split_whitespace().count();
                if heading.is_some() {
                    label.push_str(&text);
                }
            }
            Event::End(TagEnd::Heading(_)) => {
                if let Some(at) = heading.take() {
                    visit(context, at, label.as_ptr(), label.len());
                }
            }
            _ => {}
        }
    }
    words
}
