# Styling of the PDF manual that theme.yml can't do on its own, so that the
# .adoc files don't need any layout markup. Loaded by `make docs`.
class ManualPDFConverter < (Asciidoctor::Converter.for 'pdf')
  register_for 'pdf'

  # Center the text in the tip boxes
  def convert_paragraph node, opts = nil
    node.add_role 'text-center' if node.parent.context == :quote
    super
  end

  # Bold text gets the color of the role "strong" in theme.yml, and stays
  # italic in the tip boxes
  def convert_inline_quoted node
    return super unless node.type == :strong
    node.add_role 'strong'
    result = super
    in_tip_box = node.parent.parent&.context == :quote
    in_tip_box ? %(<em>#{result}</em>) : result
  end
end
